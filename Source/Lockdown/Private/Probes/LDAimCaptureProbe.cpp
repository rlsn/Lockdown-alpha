#include "Probes/LDAimCaptureProbe.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "Character/LDBasketballAnimInstance.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDImpactFx.h"
#include "Combat/LDCombatElements.h"
#include "GameFramework/Pawn.h"
#include "Combat/LDCombatDirector.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Development/LDDevTestProtocol.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "Misc/CoreDelegates.h"
#include "Framework/LDPlayerController.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Navigation/LDNavigationComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Probes/LDProbeReport.h"
#include "Probes/LDNetCreationProbe.h"
#include "UI/LDAimDecals.h"
#include "UI/LDHUD.h"
#include "UI/LDUIInks.h"
#include "UI/LDWorldLabels.h"
#include "HAL/FileManager.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Vision/LDWorldViewRelay.h"
#include "Vision/LDVisionDirector.h"
#include "Region/LDMapRegistry.h"
#include "Combat/LDFlightPath.h"
#include "UnrealClient.h"
#include "Engine/GameViewportClient.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/IConsoleManager.h"
#include "World/LDAirdropMarker.h"
#include "World/LDShowdownRingMarker.h"
#include "UObject/UObjectIterator.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace LDDemoTests
{
class FAimCaptureProbe:public TSharedFromThis<FAimCaptureProbe>
{
public:
    TWeakObjectPtr<ALDPlayerController> Owner;
    FString Output;
    bool bReview=false;
    TArray<TSharedPtr<FJsonValue>> Checks,Shots;
    TSharedRef<FJsonObject> Facts=MakeShared<FJsonObject>();
    FString Error;
    double Began=FPlatformTime::Seconds();
    double At=0.,Due=0.;
    int32 Stage=0,Step=0,Shot=0;
    int32 ShowFrame=0;
    static constexpr int32 ShowcaseFrames=240;
    // The showcase's script by frame (30 fps, 8 s): the feet at rest near the camp (no ring); Q held, its aim pushed from near to
    // far so 天女散花 opens (its arcs, walls and motes, the hands charged); Q thrown (its windup, cast bar and release); E's
    // corridor swept round; W fired on its press; a monster's cone warning; an announced airdrop's pillar and a showdown circle.
    double LastShieldAt=-100.;
    void Showcase(ALDPlayerController& PC,int32 Frame)
    {
        const FVector Base=Feet(PC);
        if(Frame==0){PC.CancelArmedCombat();Aim(PC,Base+ScreenRight(PC)*400.);}
        if(Frame==30){Aim(PC,Base+ScreenRight(PC)*200.);PC.ActivateCombatEntry(ELDCombatEntry::Q);}
        if(Frame>=30&&Frame<90){Aim(PC,Base+ScreenRight(PC)*FMath::Lerp(200.,620.,double(Frame-30)/59.));}
        if(Frame==90){PC.ConfirmArmedCombat();}
        if(Frame==125){Aim(PC,Base+ScreenRight(PC)*650.);PC.ActivateCombatEntry(ELDCombatEntry::E);}
        if(Frame>125&&Frame<165)
        {
            const double Turn=FMath::DegreesToRadians(-50.*double(Frame-125)/39.);
            Aim(PC,Base+(ScreenRight(PC)*FMath::Cos(Turn)+ScreenUp(PC)*-FMath::Sin(Turn))*650.);
        }
        if(Frame==165){PC.CancelArmedCombat();Aim(PC,Base+ScreenUp(PC)*300.);}
        if(Frame==170){PC.PressSkill(ELDCombatEntry::W);LastShieldAt=FPlatformTime::Seconds();}
        if(Frame==185){ShowCone(PC,true);}
        if(Frame==212){ShowCone(PC,false);ShowObjectives(PC,true);}
    }
    bool bCapturing=false;

    // The fast check (CaptureAimPreview.ps1 -Only / -Smoke, docs/systems/VFX.md): only the named cells run (none named: every
    // cell); -LDAimCaptureStills keeps each cell's key frames only, written as JPEG from the screenshot delegate, with no frame
    // sequence or showcase. A cell whose precondition fails is skipped with its reason; only a failed check fails the run.
    TSet<FString> Only;
    bool bStills=false,bSmoke=false;
    FString Cell;
    double CellBegan=0.,PhaseBegan=0.;
    bool bFirstTick=true;
    TSharedRef<FJsonObject> Cells=MakeShared<FJsonObject>();
    TSharedRef<FJsonObject> Phases=MakeShared<FJsonObject>();
    // Each phase's frames (wall time between probe ticks): the longest, and how many took over 100 ms.
    TSharedRef<FJsonObject> PhaseFrames=MakeShared<FJsonObject>();
    double LastTickAt=0.,PhaseLongest=0.;int32 PhaseTicks=0,PhaseOver100=0;
    // -LDAimCaptureLobbyWait=<s>: the lobby lasts this long before the match starts (a real room's wait), default .3 s.
    double LobbyWait=.3;
    FString PendingStill;
    FIntRect PendingCrop;
    // The pending still is a delivery's key frame: its mark boxes are written beside it.
    bool bPendingMarks=false;
    FDelegateHandle StillHook;
    // Packages loaded synchronously once the field is up (LD_AIM_SYNC_LOAD lines): first-use loads a preload should cover.
    FDelegateHandle SyncLoadHook;
    bool Wanted(const FString& Name) const {return Only.IsEmpty()||Only.Contains(Name.ToLower());}
    TSharedPtr<FJsonObject> CellRow(const FString& Name)
    {
        if(Name.IsEmpty()){return nullptr;}
        const TSharedPtr<FJsonObject>* Found=nullptr;
        if(Cells->TryGetObjectField(Name,Found)){return *Found;}
        TSharedRef<FJsonObject> Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("status"),TEXT("passed"));
        Cells->SetObjectField(Name,Row);return Row;
    }
    void EndCell()
    {
        if(Cell.IsEmpty()){return;}
        const double Seconds=FPlatformTime::Seconds()-CellBegan;
        TSharedPtr<FJsonObject> Row=CellRow(Cell);
        Row->SetNumberField(TEXT("seconds"),Seconds);
        UE_LOG(LogTemp,Display,TEXT("LD_AIM_CELL %s %s %.1fs"),*Cell,*Row->GetStringField(TEXT("status")),Seconds);
        Cell.Reset();
    }
    void BeginCell(const FString& Name)
    {
        if(Name==Cell){return;}
        EndCell();
        if(Name.IsEmpty()){return;}
        Cell=Name;CellBegan=FPlatformTime::Seconds();CellRow(Name);
    }
    void SkipCell(const FString& Reason)
    {
        if(TSharedPtr<FJsonObject> Row=CellRow(Cell)){Row->SetStringField(TEXT("status"),TEXT("skipped"));Row->SetStringField(TEXT("reason"),Reason);}
        UE_LOG(LogTemp,Display,TEXT("LD_AIM_CELL_SKIPPED %s: %s"),*Cell,*Reason);
    }
    bool CellSkipped() const
    {
        const TSharedPtr<FJsonObject>* Found=nullptr;
        return !Cell.IsEmpty()&&Cells->TryGetObjectField(Cell,Found)&&(*Found)->GetStringField(TEXT("status"))==TEXT("skipped");
    }
    void Phase(const TCHAR* Name)
    {
        const double Now=FPlatformTime::Seconds();
        Phases->SetNumberField(Name,Now-PhaseBegan);
        UE_LOG(LogTemp,Display,TEXT("LD_AIM_PHASE %s %.1fs longest_frame=%.0fms over100=%d frames=%d"),Name,Now-PhaseBegan,1000.*PhaseLongest,PhaseOver100,PhaseTicks);
        const TSharedRef<FJsonObject> Frames=MakeShared<FJsonObject>();
        Frames->SetNumberField(TEXT("longest_ms"),1000.*PhaseLongest);Frames->SetNumberField(TEXT("over_100ms"),PhaseOver100);Frames->SetNumberField(TEXT("frames"),PhaseTicks);
        PhaseFrames->SetObjectField(Name,Frames);
        PhaseBegan=Now;PhaseLongest=0.;PhaseTicks=0;PhaseOver100=0;
    }
    // One screenshot: a JPEG through the delegate in the fast path (Crop: that part of the frame, scaled from 1920 x 1080),
    // else the engine's PNG.
    void Shoot(const FString& PathNoExt,const FIntRect& Crop=FIntRect(),bool bMarks=false)
    {
        if(bStills)
        {
#if WITH_EDITOR
            // A still never shows the "Preparing Shaders" overlay: what the frame asks for is compiled first (the fixed
            // step holds the game while it waits).
            if(GShaderCompilingManager){GShaderCompilingManager->FinishAllCompilation();}
#endif
            PendingStill=PathNoExt+TEXT(".jpg");PendingCrop=Crop;bPendingMarks=bMarks;FScreenshotRequest::RequestScreenshot(TEXT("LDAimStill.png"),true,false);
        }
        else{FScreenshotRequest::RequestScreenshot(PathNoExt+TEXT(".png"),true,false);}
    }
    void OnStill(int32 Width,int32 Height,const TArray<FColor>& Bitmap)
    {
        if(PendingStill.IsEmpty()||Bitmap.Num()!=Width*Height){return;}
        FImageView View(Bitmap.GetData(),Width,Height);
        TArray<FColor> Part;
        if(PendingCrop.Area()>0)
        {
            const double K=double(Width)/1920.;
            const FIntRect R(FMath::Clamp(int32(PendingCrop.Min.X*K),0,Width-1),FMath::Clamp(int32(PendingCrop.Min.Y*K),0,Height-1),
                FMath::Clamp(int32(PendingCrop.Max.X*K),1,Width),FMath::Clamp(int32(PendingCrop.Max.Y*K),1,Height));
            Part.SetNumUninitialized(R.Width()*R.Height());
            for(int32 Y=0;Y<R.Height();++Y){FMemory::Memcpy(&Part[Y*R.Width()],&Bitmap[(R.Min.Y+Y)*Width+R.Min.X],R.Width()*sizeof(FColor));}
            View=FImageView(Part.GetData(),R.Width(),R.Height());
        }
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(PendingStill),true);
        Check(FImageUtils::SaveImageByExtension(*PendingStill,View,90),TEXT("A still is written"),PendingStill);
        if(bPendingMarks&&PendingCrop.Area()<=0){WriteMarkBoxes(FPaths::ChangeExtension(PendingStill,TEXT("marks.json")));}
        PendingStill.Reset();
    }
    // Beside a delivery's key frame: the screen box of each aim mark the carrier laid for the frame just drawn (fractions of the
    // frame, in the carrier's order; a body's standing ring is left out), so Scripts/AimSmokeCompare.py compares each mark's
    // own region with the accepted still's.
    void WriteMarkBoxes(const FString& Path) const
    {
        ALDPlayerController* PC=Owner.Get();
        UWorld* World=PC?PC->GetWorld():nullptr;
        if(!World){return;}
        int32 SizeX=0,SizeY=0;PC->GetViewportSize(SizeX,SizeY);
        if(SizeX<=0||SizeY<=0){return;}
        TArray<FString> Rows;
        for(TActorIterator<ALDAimDecalsActor> It(World);It;++It)
        {
            for(const LDAimDecal::FMark& Mark:It->LaidMarks())
            {
                if(Mark.Kind==LDAimDecal::EKind::Foot||Mark.Ink.A<=.01f||!(Mark.RadiusCm>1.f)){continue;}
                // The shape's outline on the ground, sampled.
                TArray<FVector,TInlineAllocator<40>> Outline;
                const FVector Along=Mark.Along.GetSafeNormal2D().IsNearlyZero()?FVector::ForwardVector:Mark.Along.GetSafeNormal2D();
                const FVector Side(-Along.Y,Along.X,0.);
                if(Mark.Kind==LDAimDecal::EKind::Corridor)
                {
                    for(const double T:{0.,1.})for(const double S:{-1.,1.}){Outline.Add(Mark.At+Along*(T*Mark.LengthCm)+Side*(S*Mark.RadiusCm));}
                }
                else if(Mark.Kind==LDAimDecal::EKind::Cone)
                {
                    Outline.Add(Mark.At);
                    const double Half=FMath::DegreesToRadians(double(Mark.HalfAngleDeg));
                    for(int32 Sample=0;Sample<=16;++Sample)
                    {
                        const double A=-Half+2.*Half*Sample/16.;
                        Outline.Add(Mark.At+(Along*FMath::Cos(A)+Side*FMath::Sin(A))*Mark.RadiusCm);
                    }
                }
                else
                {
                    for(int32 Sample=0;Sample<32;++Sample)
                    {
                        const double A=2.*PI*Sample/32.;
                        Outline.Add(Mark.At+FVector(FMath::Cos(A),FMath::Sin(A),0.)*Mark.RadiusCm);
                    }
                }
                FBox2D Box(ForceInit);
                for(const FVector& Point:Outline)
                {
                    FVector2D Screen;
                    if(PC->ProjectWorldLocationToScreen(Point,Screen,true)){Box+=Screen;}
                }
                if(!Box.bIsValid){continue;}
                const auto Fraction=[](double Value,int32 Size){return FMath::Clamp(Value/Size,0.,1.);};
                Rows.Add(FString::Printf(TEXT("{\"kind\": %d, \"threat\": %s, \"box\": [%.4f, %.4f, %.4f, %.4f]}"),int32(Mark.Kind),
                    Mark.bThreat?TEXT("true"):TEXT("false"),Fraction(Box.Min.X,SizeX),Fraction(Box.Min.Y,SizeY),Fraction(Box.Max.X,SizeX),Fraction(Box.Max.Y,SizeY)));
            }
        }
        FFileHelper::SaveStringToFile(TEXT("{\"marks\": [")+FString::Join(Rows,TEXT(", "))+TEXT("]}\n"),*Path);
    }

    bool Check(bool bPassed,const FString& Name,const FString& Detail=FString())
    {
        const TSharedRef<FJsonObject> Row=LDProbeReport::AddCheck(Checks,Name,bPassed);
        if(!Detail.IsEmpty()){Row->SetStringField(TEXT("detail"),Detail);}
        if(!Cell.IsEmpty()){Row->SetStringField(TEXT("cell"),Cell);}
        if(!bPassed&&Error.IsEmpty()){Error=Name+TEXT(": ")+Detail;}
        if(!bPassed)
        {
            if(TSharedPtr<FJsonObject> Cells0=CellRow(Cell)){Cells0->SetStringField(TEXT("status"),TEXT("failed"));Cells0->SetStringField(TEXT("reason"),Name+TEXT(": ")+Detail);}
        }
        return bPassed;
    }
    bool Finish()
    {
        EndCell();
        Phase(TEXT("last_phase"));
        Phases->SetNumberField(TEXT("total_since_engine_start"),FPlatformTime::Seconds()-GStartTime);
        UE_LOG(LogTemp,Display,TEXT("LD_AIM_PHASE total_since_engine_start %.1fs"),FPlatformTime::Seconds()-GStartTime);
        if(StillHook.IsValid()){UGameViewportClient::OnScreenshotCaptured().Remove(StillHook);StillHook.Reset();}
        if(SyncLoadHook.IsValid()){FCoreDelegates::OnSyncLoadPackage.Remove(SyncLoadHook);SyncLoadHook.Reset();}
        if(Tap){GLog->RemoveOutputDevice(Tap.Get());}
        Watch=nullptr;
        if(Owner.IsValid()){Unframe(*Owner);}
        if(Owner.IsValid()&&Owner->HUDUI){Owner->HUDUI->bDevQuietLane=false;}
        ULDBasketballAnimInstance::bDevSkipLocalOnlyClips=false;
        LDWorldLabels::bDevOwnAsThreat=false;
        FApp::SetUseFixedTimeStep(false);
        auto Report=MakeShared<FJsonObject>();
        Report->SetBoolField(TEXT("passed"),Error.IsEmpty());Report->SetStringField(TEXT("error"),Error);
        Report->SetBoolField(TEXT("review"),bReview);
        Report->SetNumberField(TEXT("stage"),Stage);Report->SetArrayField(TEXT("checks"),Checks);Report->SetArrayField(TEXT("screenshots"),Shots);
        Report->SetObjectField(TEXT("facts"),Facts);
        Report->SetObjectField(TEXT("cells"),Cells);Report->SetObjectField(TEXT("phases"),Phases);Report->SetObjectField(TEXT("phase_frames"),PhaseFrames);
        Report->SetBoolField(TEXT("stills"),bStills);Report->SetBoolField(TEXT("smoke"),bSmoke);
        if(bPerf){Report->SetArrayField(TEXT("perf"),PerfRows);Report->SetNumberField(TEXT("perf_frames"),PerfFrames);}
        LDProbeReport::Publish(Report,FPaths::Combine(Output,TEXT("AimCapture.json")));
        FPlatformMisc::RequestExit(false);
        return false;
    }
    static bool Dev(ALDPlayerController& PC,ELDDevTestOp Op,int64 Amount,FName Definition=NAME_None,uint8 Slot=0)
    {
        ELDGrowthReason Reason=ELDGrowthReason::None;
        return PC.SubmitDevTest(Op,Amount,Reason,Definition,Slot,0)!=0;
    }
    // One screenshot at a time; true while it is still on its way.
    bool Capture(const FString& Name)
    {
        if(FScreenshotRequest::IsScreenshotRequested()){return true;}
        if(!bCapturing)
        {
            const FString Stem=FPaths::GetBaseFilename(Name);
            Shoot(FPaths::Combine(Output,Stem),Name.StartsWith(TEXT("icons"))?FIntRect(1035,945,1435,1065):FIntRect());
            Shots.Add(MakeShared<FJsonValueString>(Stem+(bStills?TEXT(".jpg"):TEXT(".png"))));
            bCapturing=true;
            return true;
        }
        bCapturing=false;
        return false;
    }
    // Review captures keep every NoAI prop and every local-only Fab effect but the Cobalt starter (its listing allows AI input)
    // off the screen (THIRD_PARTY_ASSETS.md §2).
    void HideRestricted(UWorld& World) const
    {
        if(!bReview){return;}
        for(TObjectIterator<UStaticMeshComponent> It;It;++It)
        {
            UStaticMeshComponent* Mesh=*It;
            if(!IsValid(Mesh)||Mesh->GetWorld()!=&World||!Mesh->GetStaticMesh()){continue;}
            const FString Path=Mesh->GetStaticMesh()->GetPathName();
            if(Path.Contains(TEXT("/_Adapted/P5A"))||Path.Contains(TEXT("SketchfabP5A"))){Mesh->SetVisibility(false,true);}
        }
        for(TObjectIterator<UNiagaraComponent> It;It;++It)
        {
            UNiagaraComponent* Effect=*It;
            if(!IsValid(Effect)||Effect->GetWorld()!=&World||!Effect->GetAsset()){continue;}
            const FString Path=Effect->GetAsset()->GetPathName();
            if(Path.StartsWith(TEXT("/Game/ThirdParty/Fab/"))&&!Path.StartsWith(TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/"))){Effect->SetVisibility(false,true);}
        }
        for(TObjectIterator<UParticleSystemComponent> It;It;++It)
        {
            UParticleSystemComponent* Effect=*It;
            if(!IsValid(Effect)||Effect->GetWorld()!=&World||!Effect->Template){continue;}
            if(Effect->Template->GetPathName().StartsWith(TEXT("/Game/ThirdParty/Fab/"))){Effect->SetVisibility(false,true);}
        }
    }
    static FVector Feet(const ALDPlayerController& PC)
    {
        const auto* Body=Cast<ALDCharacter>(PC.GetPawn());
        return Body?Body->GetActorLocation()-FVector(0,0,Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()):FVector::ZeroVector;
    }
    // The screen's right and up on the ground (the camera's yaw), so every mark lands in view.
    static FVector ScreenRight(const ALDPlayerController& PC)
    {
        const double Yaw=PC.PlayerCameraManager?PC.PlayerCameraManager->GetCameraRotation().Yaw:0.;
        return FRotator(0.,Yaw+90.,0.).Vector();
    }
    static FVector ScreenUp(const ALDPlayerController& PC)
    {
        const double Yaw=PC.PlayerCameraManager?PC.PlayerCameraManager->GetCameraRotation().Yaw:0.;
        return FRotator(0.,Yaw,0.).Vector();
    }
    static void Aim(ALDPlayerController& PC,const FVector& Point)
    {
        if(PC.Navigation){PC.Navigation->DevSetAimRay(TPair<FVector,FVector>(Point+FVector(0,0,3000.),FVector(0,0,-1.)));}
    }
    // Wanted 0 counts the aim marks (a body's standing ring always shows); otherwise every decal laid.
    static int32 DecalsShown(UWorld& World,bool& bLive,bool bAimOnly=false)
    {
        bLive=false;
        int32 Count=0;
        for(TActorIterator<ALDAimDecalsActor> It(&World);It;++It){bLive|=It->IsLive();Count+=bAimOnly?It->ShownAimMarkCount():It->ShownCount();}
        return Count;
    }
    // The finished threats playing their release on the aim carrier.
    static int32 ReleasesShown(UWorld& World)
    {
        int32 Count=0;
        for(TActorIterator<ALDAimDecalsActor> It(&World);It;++It){Count+=It->ShownReleaseCount();}
        return Count;
    }
    static int32 ThreatsShown(UWorld& World)
    {
        int32 Count=0;
        for(TActorIterator<ALDAimDecalsActor> It(&World);It;++It){Count+=It->ShownThreatCount();}
        return Count;
    }
    // The objectives' look: an announced airdrop (its light pillar and ring) and a showdown circle, spawned for the shot only.
    TWeakObjectPtr<ALDAirdropMarker> Drop;
    TWeakObjectPtr<ALDShowdownRingMarker> Circle;
    void ShowObjectives(ALDPlayerController& PC,bool bShow)
    {
        if(ALDAirdropMarker* Old=Drop.Get()){Old->Destroy();}
        if(ALDShowdownRingMarker* Old=Circle.Get()){Old->Destroy();}
        if(!bShow){return;}
        UWorld* World=PC.GetWorld();
        FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        FString Why;
        FLDAirdropView View;View.Serial=1;View.Phase=ELDAirdropPhase::Announced;View.PositionCm=Feet(PC)+ScreenRight(PC)*520.+ScreenUp(PC)*160.;
        if(ALDAirdropMarker* Made=World->SpawnActor<ALDAirdropMarker>(ALDAirdropMarker::StaticClass(),FTransform(View.PositionCm),Spawn))
        {
            Check(Made->Build(View,260.,1,Why),TEXT("The airdrop marker builds"),Why);
            Check(Made->IsBeaconVisible(),TEXT("The announced airdrop stands its beacon"));
            Drop=Made;
        }
        const FVector Centre=Feet(PC)+ScreenRight(PC)*120.-ScreenUp(PC)*260.;
        if(ALDShowdownRingMarker* Made=World->SpawnActor<ALDShowdownRingMarker>(ALDShowdownRingMarker::StaticClass(),FTransform(Centre),Spawn))
        {
            Check(Made->Build(Centre,1,0xD0000001u,ALDShowdownRingMarker::SafeColor(),Why),TEXT("The showdown circle builds"),Why);
            Made->Show(420.,false,0.);
            Circle=Made;
        }
    }
    // The white (no element) own look of each delivery in a row from Left: a thrown landing, a self area, a corridor and a lock.
    static void LayWhiteRow(ALDPlayerController& PC,const FVector& Middle)
    {
        const FVector Lift(0,0,3);const FVector Right=ScreenRight(PC);
        const FLinearColor White(1.f,1.f,1.f,.95f);
        LDAimDecal::FMark Thrown;Thrown.Kind=LDAimDecal::EKind::Area;Thrown.At=Middle-Right*480.+Lift;Thrown.RadiusCm=95.f;Thrown.Ink=White;Thrown.Element=0;
        Thrown.bArc=true;Thrown.From=Middle-Right*700.+FVector(0,0,LDAimDecal::ArcFromCm);
        PC.HUDUI->DevAimMarks.Add(Thrown);
        LDAimDecal::FMark Self=Thrown;Self.At=Middle-Right*190.+Lift;Self.bArc=false;
        PC.HUDUI->DevAimMarks.Add(Self);
        LDAimDecal::FMark Line;Line.Kind=LDAimDecal::EKind::Corridor;Line.At=Middle+Right*20.+Lift;Line.Along=Right;Line.RadiusCm=50.f;Line.LengthCm=330.f;
        Line.Ink=White;Line.Element=0;
        PC.HUDUI->DevAimMarks.Add(Line);
        LDAimDecal::FMark Lock;Lock.Kind=LDAimDecal::EKind::Lock;Lock.At=Middle+Right*520.+Lift;Lock.RadiusCm=58.f;Lock.Ink=White;Lock.Element=0;
        PC.HUDUI->DevAimMarks.Add(Lock);
    }
    TArray<TWeakObjectPtr<ULightComponent>> SunsOff;
    // A monster's cone warning (the authority's cone looks are monster skills): a cone mark laid with the frame's own.
    static void ShowCone(ALDPlayerController& PC,bool bShow)
    {
        if(!PC.HUDUI){return;}
        PC.HUDUI->DevAimMarks.Reset();
        if(!bShow){return;}
        LDAimDecal::FMark Cone;Cone.Kind=LDAimDecal::EKind::Cone;Cone.At=Feet(PC)+ScreenRight(PC)*560.+FVector(0,0,3);
        Cone.Along=-ScreenRight(PC);Cone.RadiusCm=480.f;Cone.HalfAngleDeg=32.f;Cone.Ink=FLinearColor(1.f,.32f,.12f,.92f);
        // A monster's fan warning, as the ground pass lays it (a threat), half charged.
        Cone.bThreat=true;Cone.Progress=.5f;
        PC.HUDUI->DevAimMarks.Add(Cone);
    }
    // The mechanics feel pass (Artifacts/overnight/mechanics-phase1): every moment through the server's own path. The own body
    // is pushed by its own hand (the room is peaceful, which turns away anyone else's control on it) through ApplyKnockback (ALDCombatDirector::DevKnockback: watched, blocked by a wall or a body
    // and answered as any push), walls, mines, tapes, stakes, chains and flights come from real casts of installed cards, a
    // wall is struck by a camp member (DevStrikeCreations) and a board is shot at (DevLaunchFlightAtBoard). Each clip runs at
    // a fixed 1/60 s step, a frame every few ticks (about 50 ms of game time apart), so its stills make a strip and a clip.
    // -ExtraExec 'ld.Feel.Legacy 1' shows the same cells as before the pass.
    FVector MechDir=FVector::ForwardVector, MechPoint=FVector::ZeroVector;
    TWeakObjectPtr<ALDCharacter> MechOther;
    static ALDCharacter* SelfOf(ALDPlayerController& PC){return Cast<ALDCharacter>(PC.GetPawn());}
    static ALDCombatDirector* CombatOf(ALDPlayerController& PC)
    {
        ALDGameMode* Mode=PC.GetWorld()?PC.GetWorld()->GetAuthGameMode<ALDGameMode>():nullptr;
        return Mode?Mode->Combat.Get():nullptr;
    }
    // The nearest other living body (a camp member in the solo room), or null.
    static ALDCharacter* NearestOther(ALDPlayerController& PC,double WithinCm=1.e6)
    {
        ALDCharacter* Self=SelfOf(PC);
        const ALDCombatDirector* Combat=CombatOf(PC);
        ALDCharacter* Best=nullptr;double BestSq=WithinCm*WithinCm;
        for(TActorIterator<ALDCharacter> It(PC.GetWorld());It;++It)
        {
            // Authority bodies other than the own stand hidden (proxies show them), so hidden is no test here. Only a living
            // combat body counts (a fallen member's actor can outlive its body; a creation handed to it would find no keeper).
            if(*It==Self||!IsValid(*It)){continue;}
            const FLDBodyCombatState* State=Combat?Combat->StateFor(*It):nullptr;
            if(Combat&&(!State||State->bPendingDeath)){continue;}
            const double Sq=FVector::DistSquared2D(It->GetActorLocation(),Self?Self->GetActorLocation():FVector::ZeroVector);
            if(Sq<BestSq){BestSq=Sq;Best=*It;}
        }
        return Best;
    }
    // How far a body-sized sphere runs from Foot along Way before static geometry stops it, and whether ground lies under its
    // path all the way.
    static double ClearRun(UWorld& World,const FVector& Foot,const FVector& Way,double MaxCm,bool& bGround)
    {
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDMechClear),false);
        for(TActorIterator<APawn> It(&World);It;++It){Query.AddIgnoredActor(*It);}
        FHitResult Hit;
        const FVector Start=Foot+FVector(0,0,70);
        const double Run=World.SweepSingleByChannel(Hit,Start,Start+Way*MaxCm,FQuat::Identity,ECC_WorldStatic,FCollisionShape::MakeSphere(38.f),Query)
            ?Hit.Distance:MaxCm;
        bGround=true;
        for(double Along=100.;Along<Run;Along+=150.)
        {
            FHitResult Floor;
            const FVector Under=Foot+Way*Along;
            if(!World.LineTraceSingleByChannel(Floor,Under+FVector(0,0,200),Under-FVector(0,0,200),ECC_WorldStatic,Query)){bGround=false;break;}
        }
        return Run;
    }
    // How far a body's own capsule (the Pawn channel its movement and the server's push sweep use, so blocking volumes and
    // low curbs count, other bodies not) runs from Foot along Way before something stops it, up to MaxCm. OutHit: what stopped it.
    static double BodyRun(UWorld& World,const FVector& Foot,const FVector& Way,double MaxCm,FHitResult* OutHit=nullptr)
    {
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDMechBodyRun),false);
        for(TActorIterator<APawn> It(&World);It;++It){Query.AddIgnoredActor(*It);}
        FHitResult Hit;
        const FVector Start=Foot+FVector(0,0,96);
        const bool bHit=World.SweepSingleByChannel(Hit,Start,Start+Way*MaxCm,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(40.f,92.f),Query);
        if(OutHit){*OutHit=Hit;}
        return bHit&&!Hit.bStartPenetrating?Hit.Distance:Hit.bStartPenetrating?0.:MaxCm;
    }
    static FVector FootOf(const ALDCharacter& Body)
    {
        return Body.GetActorLocation()-FVector(0,0,Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    }
    // Every other body by distance from the own one.
    static TArray<ALDCharacter*> Others(ALDPlayerController& PC)
    {
        TArray<ALDCharacter*> Out;
        ALDCharacter* Self=SelfOf(PC);
        for(TActorIterator<ALDCharacter> It(PC.GetWorld());It;++It){if(*It!=Self&&IsValid(*It)){Out.Add(*It);}}
        const FVector Home=Self?Self->GetActorLocation():FVector::ZeroVector;
        Out.Sort([&Home](const ALDCharacter& A,const ALDCharacter& B)
            {return FVector::DistSquared2D(A.GetActorLocation(),Home)<FVector::DistSquared2D(B.GetActorLocation(),Home);});
        return Out;
    }
    // A camp member with a run of MinCm..MaxCm from its foot along one of 16 ways (bWallEnds: the run ends on a wall in
    // range; otherwise at least MaxCm clear; bConcrete: that wall is concrete by the server's own wall classes, so a slam
    // throws chips). MechOther, MechPoint (its foot) and MechDir on success.
    bool FindMemberRun(ALDPlayerController& PC,double MinCm,double MaxCm,bool bWallEnds,bool bConcrete=false)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return false;}
        for(ALDCharacter* Member:Others(PC))
        {
            const FVector Foot=FootOf(*Member);
            // Across the screen first, so the flight stays clear of the action bar.
            static const int32 Turns[]={0,8,1,7,9,15,2,6,10,14,3,5,11,13,4,12};
            for(const int32 Turn:Turns)
            {
                const FVector Way=ScreenRight(PC).RotateAngleAxis(Turn*22.5,FVector::UpVector);
                bool bGround=false;
                const double Run=ClearRun(*World,Foot,Way,MaxCm+200.,bGround);
                if(!(bWallEnds?(Run>=MinCm&&Run<=MaxCm&&bGround):(Run>=MaxCm&&bGround))){continue;}
                // The body's own sweep agrees: it meets that wall (not a blocking volume sooner, nor nothing at all).
                FHitResult WallHit;
                const double BodyCm=BodyRun(*World,Foot,Way,MaxCm+200.,&WallHit);
                if(bWallEnds?FMath::Abs(BodyCm-Run)>60.:BodyCm<MaxCm){continue;}
                if(bConcrete&&(!WallHit.bBlockingHit||ULDCharacterMovementComponent::SurfaceOf(WallHit)!=ELDWallSurface::Concrete)){continue;}
                // Nobody else on the way: the pushed member must meet the wall (or run its whole way), not another body.
                bool bOpen=true;
                for(ALDCharacter* Near:Others(PC))
                {
                    if(Near==Member){continue;}
                    const FVector NearFoot=FootOf(*Near);
                    if(FMath::PointDistToSegment(FVector(NearFoot.X,NearFoot.Y,0.),FVector(Foot.X,Foot.Y,0.),FVector(Foot.X,Foot.Y,0.)+Way*Run)<130.){bOpen=false;break;}
                }
                if(bOpen){MechOther=Member;MechPoint=Foot;MechDir=Way;return true;}
            }
        }
        return false;
    }
    // Two camp members 1.5-5 m apart with open ground between: the first pushed at the second.
    bool FindMemberPair(ALDPlayerController& PC)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return false;}
        const TArray<ALDCharacter*> All=Others(PC);
        for(ALDCharacter* A:All)
        {
            for(ALDCharacter* B:All)
            {
                if(A==B){continue;}
                const FVector From=FootOf(*A),To=FootOf(*B);
                const double Gap=FVector::Dist2D(From,To);
                if(Gap<150.||Gap>500.){continue;}
                const FVector Way=FVector(To-From).GetSafeNormal2D();
                bool bGround=false;
                if(ClearRun(*World,From,Way,Gap,bGround)<Gap-1.||!bGround){continue;}
                MechOther=A;MechPoint=From;MechDir=Way;return true;
            }
        }
        return false;
    }
    // A spot near the own body with a run of at least MinCm..MaxCm along one of 16 ways (Stop: the run must end on a wall
    // within the range). The camera's right first, so the motion runs across the screen.
    // No other body within ClearCm of the segment From..To, nor of the spot itself.
    static bool NoBodyNear(ALDPlayerController& PC,const FVector& From,const FVector& To,double ClearCm)
    {
        for(ALDCharacter* Member:Others(PC))
        {
            if(FMath::PointDistToSegment(FVector(FootOf(*Member).X,FootOf(*Member).Y,0.),FVector(From.X,From.Y,0.),FVector(To.X,To.Y,0.))<ClearCm)
            {return false;}
        }
        return true;
    }
    bool FindSpot(ALDPlayerController& PC,double MinCm,double MaxCm,bool bWallEnds,bool bNoBodies=false)
    {
        UWorld* World=PC.GetWorld();
        if(!World||!SelfOf(PC)){return false;}
        const FVector Home=Feet(PC);
        for(const double Ring:{0.,600.,1200.,1800.,2400.,3200.})
        {
            for(int32 Spoke=0;Spoke<(Ring>0.?12:1);++Spoke)
            {
                const FVector Spot=Home+FRotator(0.,Spoke*30.,0.).Vector()*Ring;
                FHitResult Floor;
                FCollisionQueryParams Query(SCENE_QUERY_STAT(LDMechSpot),false);
                if(!World->LineTraceSingleByChannel(Floor,Spot+FVector(0,0,600),Spot-FVector(0,0,600),ECC_WorldStatic,Query)){continue;}
                const FVector Foot=Floor.ImpactPoint;
                // The street the body stands on, never a roof or a pit.
                if(FMath::Abs(Foot.Z-Home.Z)>120.){continue;}
                for(int32 Turn=0;Turn<16;++Turn)
                {
                    const FVector Way=ScreenRight(PC).RotateAngleAxis(Turn*22.5,FVector::UpVector);
                    bool bGround=false;
                    const double Run=ClearRun(*World,Foot,Way,MaxCm+200.,bGround);
                    const bool bFits=(bWallEnds?(Run>=MinCm&&Run<=MaxCm&&bGround):(Run>=MaxCm&&bGround))
                        &&(!bNoBodies||NoBodyNear(PC,Foot-Way*400.,Foot+Way*(Run+600.),350.));
                    if(bFits){MechPoint=Foot;MechDir=Way;return true;}
                }
            }
        }
        return false;
    }
    // The bouncing flight's spot (aim_bounce): where the E flight, launched from the feet the teleport stands the body on,
    // meets a static wall MinCm..MaxCm out on the authority's own skill-reach query (LDFlightPath::ClearCm on the sight this
    // client built) and strikes it 25..60 degrees off its normal, so the reflected leg leaves the first corridor in the still.
    bool FindBounceSpot(ALDPlayerController& PC,double MinCm,double MaxCm)
    {
        UWorld* World=PC.GetWorld();
        const ALDWorldViewRelay* BounceView=PC.LocalView();
        const FLDSightGeometry* BounceSight=BounceView?BounceView->ReadLocalSight():nullptr;
        const ULDMapRegistry* BounceRegistry=World?World->GetSubsystem<ULDMapRegistry>():nullptr;
        BounceMiss.Reset();
        if(!World||!SelfOf(PC)||!BounceSight||!BounceRegistry)
        {
            BounceMiss=FString::Printf(TEXT("sight=%d registry=%d"),BounceSight!=nullptr,BounceRegistry!=nullptr);
            return false;
        }
        const FLDCombatEntryView* BounceEntry=PC.CombatView.Entries.FindByPredicate([](const FLDCombatEntryView& Each){return Each.Entry==ELDCombatEntry::E;});
        const double BounceReach=BounceEntry&&BounceEntry->RangeCm>0?double(BounceEntry->RangeCm):800.;
        const double BounceEye=LDFlightPath::EyeCm(*BounceRegistry);
        const double CosLow=FMath::Cos(FMath::DegreesToRadians(60.)),CosHigh=FMath::Cos(FMath::DegreesToRadians(25.));
        const FVector Home=Feet(PC);
        // Counts for the skip reason, and the nearest fallback when no spot passes the strict test: a wall 150 cm out to
        // 150 cm short of the reach, struck 15..75 degrees off its normal, bodies near allowed (scored last).
        int32 Floors=0,Faults=0,Stops=0,InRange=0,Normals=0;
        double BestScore=TNumericLimits<double>::Max();
        FVector BestStand=FVector::ZeroVector,BestWay=FVector::ZeroVector;
        const double FallLow=FMath::Cos(FMath::DegreesToRadians(75.)),FallHigh=FMath::Cos(FMath::DegreesToRadians(15.));
        for(const double Ring:{0.,600.,1200.,1800.,2400.,3200.})
        {
            for(int32 Spoke=0;Spoke<(Ring>0.?12:1);++Spoke)
            {
                const FVector Spot=Home+FRotator(0.,Spoke*30.,0.).Vector()*Ring;
                FHitResult Floor;
                FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBounceSpot),false);
                if(!World->LineTraceSingleByChannel(Floor,Spot+FVector(0,0,600),Spot-FVector(0,0,600),ECC_WorldStatic,Query)
                    ||FMath::Abs(Floor.ImpactPoint.Z-Home.Z)>120.){continue;}
                ++Floors;
                const FVector BounceStand=StandPoint(PC,Floor.ImpactPoint);
                for(int32 Turn=0;Turn<16;++Turn)
                {
                    const FVector Way=ScreenRight(PC).RotateAngleAxis(Turn*22.5,FVector::UpVector);
                    double BounceRun=0.;
                    if(!LDFlightPath::ClearCm(*BounceSight,BounceStand,Way,BounceReach,BounceRun)){++Faults;continue;}
                    if(BounceRun>=BounceReach){continue;}
                    ++Stops;
                    if(BounceRun<150.||BounceRun>BounceReach-150.){continue;}
                    ++InRange;
                    const FVector BounceNormal=LDFlightPath::StaticWallNormal(*World,
                        LDFlightPath::OnGround(*BounceRegistry,BounceStand+Way*BounceRun),BounceEye,Way);
                    if(BounceNormal.IsNearlyZero()){continue;}
                    ++Normals;
                    const double BounceCos=FMath::Abs(FVector::DotProduct(Way,BounceNormal));
                    const bool bClear=NoBodyNear(PC,BounceStand-Way*400.,BounceStand+Way*(BounceRun+600.),350.);
                    if(BounceRun>=MinCm&&BounceRun<=MaxCm&&BounceCos>=CosLow&&BounceCos<=CosHigh&&bClear)
                    {
                        MechPoint=BounceStand;MechDir=Way;return true;
                    }
                    if(BounceCos<FallLow||BounceCos>FallHigh){continue;}
                    const double Score=FMath::Abs(FMath::RadiansToDegrees(FMath::Acos(BounceCos))-40.)+Ring/100.+(bClear?0.:1000.);
                    if(Score<BestScore){BestScore=Score;BestStand=BounceStand;BestWay=Way;}
                }
            }
        }
        if(!BestWay.IsNearlyZero()){MechPoint=BestStand;MechDir=BestWay;return true;}
        BounceMiss=FString::Printf(TEXT("reach=%.0f floors=%d faults=%d stops=%d in_range=%d normals=%d"),
            BounceReach,Floors,Faults,Stops,InRange,Normals);
        return false;
    }
    // Why FindBounceSpot found no spot (the counts of each test passed), for the cell's skip reason.
    FString BounceMiss;
    // The teleport (ALDGameMode::DevTeleport) sweeps a capsule down from the point and refuses a start inside anything or a
    // landing off the walkable ground: the nearest of a few spots round Foot that passes the same sweep, on the street's level
    // and clear of other bodies.
    static FVector StandPoint(ALDPlayerController& PC,const FVector& Foot)
    {
        UWorld* World=PC.GetWorld();
        const ALDCharacter* Self=SelfOf(PC);
        if(!World||!Self){return Foot;}
        const UCapsuleComponent* Capsule=Self->GetCapsuleComponent();
        const float Half=Capsule->GetScaledCapsuleHalfHeight();
        const FCollisionShape Shape=FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(),Half);
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDMechStand),false);
        Query.AddIgnoredActor(Self);
        const FVector Right=FVector::CrossProduct(ScreenRight(PC),FVector::UpVector);
        for(const FVector& Offset:{FVector::ZeroVector,ScreenRight(PC)*120.,-ScreenRight(PC)*120.,Right*120.,-Right*120.,
            ScreenRight(PC)*240.,-ScreenRight(PC)*240.,Right*240.,-Right*240.})
        {
            const FVector Spot=Foot+Offset;
            FHitResult Hit;
            const FVector Start=Spot+FVector(0,0,250.+Half);
            if(!World->SweepSingleByChannel(Hit,Start,Spot-FVector(0,0,400.),FQuat::Identity,ECC_Pawn,Shape,Query)
                ||Hit.bStartPenetrating||FMath::Abs(Hit.Location.Z-Half-Foot.Z)>120.){continue;}
            if(Cast<APawn>(Hit.GetActor())){continue;}
            return Hit.Location-FVector(0,0,Half);
        }
        return Foot;
    }
    void GoTo(ALDPlayerController& PC,const FVector& Foot)
    {
        ELDGrowthReason Reason=ELDGrowthReason::None;
        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,StandPoint(PC,Foot)+FVector(0,0,250.));
    }
    TWeakObjectPtr<ALDCharacter> MechSecond;
    // MechOther (the near camp member) with MechDir pointing from it to the own body's spot Gap cm away, the own body sent
    // there: a creation laid half way lies between them, and the member pushed toward the own body crosses it.
    bool FaceMember(ALDPlayerController& PC,double Gap)
    {
        ALDCharacter* Other=NearestOther(PC);
        if(!Other){return false;}
        MechOther=Other;
        UWorld* World=PC.GetWorld();
        const FVector From=FootOf(*Other);
        MechDir=-ScreenRight(PC);
        static const int32 Turns[]={0,8,1,7,9,15,2,6,10,14};
        for(const int32 Turn:Turns)
        {
            const FVector Way=(-ScreenRight(PC)).RotateAngleAxis(Turn*22.5,FVector::UpVector);
            bool bGround=false;
            if(World&&ClearRun(*World,From,Way,Gap+100.,bGround)>=Gap+100.&&bGround){MechDir=Way;break;}
        }
        GoTo(PC,From+MechDir*Gap);
        return true;
    }
    // ---- Clean field, framing and creation log evidence.
    // Every cell starts on a clean field: every creation of the match ends (ALDCombatDirector::DevClearCreations), the framing
    // camera is let go and the hand-laid marks are dropped, so nothing a cell left (a wall, a puddle, a flight) stands in the next.
    FVector MechLaunch=FVector::ForwardVector, MechStand=FVector::ZeroVector, MechFace=FVector::ForwardVector;
    FVector MechBoard=FVector::ZeroVector;
    double MechRun=0.;
    // The creation lines the combat log wrote (the own trap set off, the board's body rebound), gathered per cell.
    struct FCreationLogTap final:FOutputDevice
    {
        FCriticalSection Lock;
        TArray<FString> Lines;
        virtual void Serialize(const TCHAR* Text,ELogVerbosity::Type,const FName&) override
        {
            if(!Text||(!FCString::Strstr(Text,TEXT("LD_COMBAT_TRAP_OWN_SETOFF"))&&!FCString::Strstr(Text,TEXT("LD_COMBAT_BOARD_REBOUND"))
                &&!FCString::Strstr(Text,TEXT("LD_COMBAT_REFLECT"))&&!FCString::Strstr(Text,TEXT("LD_COMBAT_THORN_RETURN")))){return;}
            FScopeLock Guard(&Lock);Lines.Add(Text);
        }
        TArray<FString> Take(){FScopeLock Guard(&Lock);TArray<FString> Out=MoveTemp(Lines);Lines.Reset();return Out;}
    };
    TUniquePtr<FCreationLogTap> Tap;
    TArray<FString> CellLogLines;
    void TakeLogLines(){if(Tap){CellLogLines.Append(Tap->Take());}}
    int32 LogLines(const TCHAR* Needle) const
    {
        int32 Count=0;
        for(const FString& Line:CellLogLines){Count+=Line.Contains(Needle)?1:0;}
        return Count;
    }
    void LogFacts()
    {
        TakeLogLines();
        Facts->SetStringField(Cell+TEXT("_log"),FString::Join(CellLogLines,TEXT(" | ")));
    }
    // A camera of the game's own look over Focus (Arm: the game's arm length, LDCamera::DefaultArmLength 2250; shorter is
    // closer), held until the cell ends: a clip frames the whole moment instead of the own body's surroundings.
    TWeakObjectPtr<ACameraActor> FrameCam;
    void FrameOn(ALDPlayerController& PC,const FVector& Focus,float Arm)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return;}
        ACameraActor* View=FrameCam.Get();
        if(!View)
        {
            FActorSpawnParameters Spawn;Spawn.ObjectFlags|=RF_Transient;
            View=World->SpawnActor<ACameraActor>(Spawn);
            if(!View){return;}
            // The live body's camera (its post process, the vision mist included), else the default one's.
            const ALDCharacter* Self=SelfOf(PC);
            const UCameraComponent* Game=Self&&Self->Camera?Self->Camera.Get():GetDefault<ALDCharacter>()->Camera.Get();
            if(Game)
            {
                View->GetCameraComponent()->SetFieldOfView(Game->FieldOfView);
                View->GetCameraComponent()->PostProcessSettings=Game->PostProcessSettings;
                View->GetCameraComponent()->PostProcessBlendWeight=Game->PostProcessBlendWeight;
            }
            View->GetCameraComponent()->bConstrainAspectRatio=false;
            FrameCam=View;
        }
        View->SetActorTransform(ALDCharacter::DefaultArmCameraPose(Focus,Arm));
        PC.SetDevArtCaptureCamera(View);
        PC.SetViewTarget(View);
        Facts->SetStringField(Cell+TEXT("_frame"),FString::Printf(TEXT("focus=%s arm=%.0f"),*Focus.ToString(),Arm));
    }
    void Unframe(ALDPlayerController& PC)
    {
        if(ACameraActor* View=FrameCam.Get()){PC.SetDevArtCaptureCamera(nullptr);View->Destroy();}
        FrameCam.Reset();
    }
    void ClearField(ALDPlayerController& PC,const FString& NextCell)
    {
        if(ALDCombatDirector* Combat=CombatOf(PC)){Facts->SetNumberField(NextCell+TEXT("_cleared"),Combat->DevClearCreations());}
        Unframe(PC);
        Watch=nullptr;
        if(PC.HUDUI){PC.HUDUI->DevAimMarks.Reset();}
        TakeLogLines();CellLogLines.Reset();
    }
    // Polled every probe tick until it returns true or WatchUntil passes (a moment no fixed settle can hit, such as a creation
    // appearing at its cast's release).
    TFunction<bool(ALDPlayerController&)> Watch;
    double WatchUntil=0.;
    // As soon as the own wall (bTape: tape) stands, every own creation passes to the camp member MechOther (else the nearest):
    // the frames that follow show its rise or laying warning as another seat's.
    void HandOnAppear(bool bTape)
    {
        Watch=[this,bTape](ALDPlayerController& PC)
        {
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);
            ALDCharacter* Other=MechOther.IsValid()?MechOther.Get():NearestOther(PC);
            if(!Combat||!Self||!Other){return true;}
            FVector A,B;double Half=0.;bool bRisen=false;
            if(!(bTape?Combat->DevOwnTape(*Self,A,B):Combat->DevOwnWall(*Self,A,B,Half,bRisen))){return false;}
            Facts->SetNumberField(Cell+TEXT("_handed"),Combat->DevHandCreationsTo(*Self,*Other));
            Facts->SetBoolField(Cell+TEXT("_handed_while_rising"),bTape||!bRisen);
            return true;
        };
        WatchUntil=FPlatformTime::Seconds()+4.;
    }
    // Whether the point stands inside the frame (Margin: the share of the frame kept clear at each edge).
    static bool InFrame(ALDPlayerController& PC,const FVector& Point,double Margin=.03)
    {
        int32 Width=0,Height=0;PC.GetViewportSize(Width,Height);
        FVector2D Screen;
        return Width>0&&Height>0&&PC.ProjectWorldLocationToScreen(Point,Screen,true)
            &&Screen.X>=Margin*Width&&Screen.X<=(1.-Margin)*Width&&Screen.Y>=Margin*Height&&Screen.Y<=(1.-Margin)*Height;
    }
    // A camp member up the screen from the own body Gap cm away (the way between them open), the own body sent there: a tape
    // laid half way runs across the screen with both posts in a gameplay frame.
    bool FaceMemberUp(ALDPlayerController& PC,double Gap)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return false;}
        static const int32 Tilts[]={0,1,-1,2,-2,3,-3};
        for(ALDCharacter* Member:Others(PC))
        {
            const FVector From=FootOf(*Member);
            for(const int32 Tilt:Tilts)
            {
                const FVector Way=(-ScreenUp(PC)).RotateAngleAxis(Tilt*15.,FVector::UpVector);
                bool bGround=false;
                if(ClearRun(*World,From,Way,Gap+120.,bGround)<Gap+120.||!bGround){continue;}
                MechOther=Member;MechDir=Way;MechPoint=From+Way*Gap;
                GoTo(PC,MechPoint);
                return true;
            }
        }
        return false;
    }
    // The spring trap's scene: a camp member with open ground 3.2 m along Way to the trap (no other body near it), the trap's
    // launch way square to that with 7 m of open ground, and the own body standing 3.3 m back along the launch (the throw
    // from it is the launch). MechOther, MechPoint (the trap), MechDir (the push), MechLaunch and MechStand.
    bool FindTrapScene(ALDPlayerController& PC)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return false;}
        for(ALDCharacter* Member:Others(PC))
        {
            const FVector From=FootOf(*Member);
            for(int32 Turn=0;Turn<16;++Turn)
            {
                const FVector Way=ScreenRight(PC).RotateAngleAxis(Turn*22.5,FVector::UpVector);
                bool bGround=false;
                if(ClearRun(*World,From,Way,520.,bGround)<520.||!bGround){continue;}
                const FVector TrapAt=From+Way*320.;
                bool bClear=true;
                for(ALDCharacter* Near:Others(PC))
                {
                    if(Near==Member){continue;}
                    const FVector Foot=FootOf(*Near);
                    if(FVector::Dist2D(Foot,TrapAt)<260.||FMath::PointDistToSegment(FVector(Foot.X,Foot.Y,0.),FVector(From.X,From.Y,0.),FVector(TrapAt.X,TrapAt.Y,0.))<150.)
                    {bClear=false;break;}
                }
                if(!bClear){continue;}
                for(const double Sign:{1.,-1.})
                {
                    const FVector Launch=FVector::CrossProduct(Way,FVector::UpVector)*Sign;
                    bool bOut=false,bBack=false;
                    if(ClearRun(*World,TrapAt,Launch,700.,bOut)<700.||!bOut||ClearRun(*World,TrapAt,-Launch,380.,bBack)<370.||!bBack){continue;}
                    MechOther=Member;MechPoint=TrapAt;MechDir=Way;MechLaunch=Launch;MechStand=TrapAt-Launch*330.;
                    return true;
                }
            }
        }
        return false;
    }
    // Two camp members 1.2-3.4 m apart with open ground on one side of them: a wall raised 95 cm off their line, along it, and
    // the own body 4.2 m further out on that side (its throw square to the line lays the wall along it). MechOther and
    // MechSecond, MechPoint (the wall), MechDir (the side, from the wall toward the own body) and MechStand.
    bool FindConductScene(ALDPlayerController& PC)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return false;}
        const TArray<ALDCharacter*> All=Others(PC);
        for(ALDCharacter* First:All)
        {
            for(ALDCharacter* Second:All)
            {
                if(First==Second){continue;}
                const FVector FromA=FootOf(*First),ToB=FootOf(*Second);
                const double Gap=FVector::Dist2D(FromA,ToB);
                if(Gap<120.||Gap>340.){continue;}
                const FVector Way=FVector(ToB-FromA).GetSafeNormal2D();
                const FVector Mid=(FromA+ToB)*.5;
                for(const double Sign:{1.,-1.})
                {
                    const FVector Side=FVector::CrossProduct(Way,FVector::UpVector)*Sign;
                    const FVector WallAt=Mid+Side*95.;
                    bool bGround=false;
                    if(ClearRun(*World,WallAt,Side,520.,bGround)<520.||!bGround){continue;}
                    MechOther=First;MechSecond=Second;MechPoint=WallAt;MechDir=Side;MechStand=Mid+Side*(95.+420.);
                    return true;
                }
            }
        }
        return false;
    }
    // The board's scene: a camp member 4.5 m from the own body's spot along an open way, the board to stand 1.2 m in front of
    // the own body turned 40 degrees off the member, so the member pushed at the board strikes it at an angle and leaves it
    // over open ground. MechOther, MechStand and MechFace (the way the board is to be set).
    bool FindBoardScene(ALDPlayerController& PC)
    {
        UWorld* World=PC.GetWorld();
        if(!World){return false;}
        for(ALDCharacter* Member:Others(PC))
        {
            const FVector From=FootOf(*Member);
            for(int32 Turn=0;Turn<16;++Turn)
            {
                const FVector Way=ScreenRight(PC).RotateAngleAxis(Turn*22.5,FVector::UpVector);
                bool bGround=false;
                if(ClearRun(*World,From,Way,560.,bGround)<560.||!bGround||BodyRun(*World,From,Way,560.)<560.){continue;}
                const FVector Stand=From+Way*450.;
                for(const double Tilt:{40.,-40.})
                {
                    const FVector Face=(-Way).RotateAngleAxis(Tilt,FVector::UpVector);
                    const FVector BoardAt=Stand+Face*120.;
                    const FVector In=FVector(BoardAt-From).GetSafeNormal2D();
                    const FVector Out=(In-2.*FVector::DotProduct(In,Face)*Face).GetSafeNormal2D();
                    bool bOut=false;
                    if(ClearRun(*World,BoardAt,Out,400.,bOut)<400.||!bOut||BodyRun(*World,BoardAt,Out,400.)<400.){continue;}
                    MechOther=Member;MechStand=Stand;MechFace=Face;MechDir=Way;
                    return true;
                }
            }
        }
        return false;
    }
    // The own board as it stands (MechBoard, MechFace: its face normal); false when it is gone.
    bool ReadBoard(ALDPlayerController& PC)
    {
        ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);
        FVector Along=FVector::ZeroVector;
        if(!Combat||!Self||!Combat->DevOwnBoard(*Self,MechBoard,Along)){return false;}
        MechFace=FVector(-Along.Y,Along.X,0.).GetSafeNormal();
        // The normal on the board's far side from its keeper (the side an incoming flight meets).
        if(FVector::DotProduct(MechFace,FVector(MechBoard-Feet(PC)))<0.){MechFace=-MechFace;}
        return !MechFace.IsNearlyZero();
    }
    template<typename FAdd>
    void AddMechanicCells(const FAdd& Add,FString& Group)
    {
        // One clip: Start at its first frame, then Frames-1 frames as fast as the screenshots go, at a fixed 1/60 s step.
        const auto Clip=[&Add](const FString& Stem,int32 Frames,TFunction<void(ALDPlayerController&)> Start)
        {
            Add(*FString::Printf(TEXT("%s_00.png"),*Stem),0.,-1,[Start](ALDPlayerController& PC)
            {FApp::SetUseFixedTimeStep(true);FApp::SetFixedDeltaTime(1./60.);if(Start){Start(PC);}});
            for(int32 Index=1;Index<Frames;++Index){Add(*FString::Printf(TEXT("%s_%02d.png"),*Stem,Index),0.,-1,nullptr);}
            Add(TEXT(""),0.,-1,[](ALDPlayerController&){FApp::SetUseFixedTimeStep(false);});
        };
        const auto Wait=[&Add](double Settle,TFunction<void(ALDPlayerController&)> Do){Add(TEXT(""),Settle,-1,MoveTemp(Do));};
        const auto Card=[&Wait](const TCHAR* Id,uint8 Slot)
        {Wait(.35,[Id,Slot](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::InstallCard,0,FName(Id),Slot);});};
        const auto Fresh=[&Wait]()
        {
            Wait(.35,[](ALDPlayerController& PC){PC.CancelArmedCombat();Dev(PC,ELDDevTestOp::ClearCards,0);});
            Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::RefillResources,0);});
        };
        const auto Push=[this](ALDPlayerController& PC,ALDCharacter* Victim,ALDCharacter* Holder,const FVector& Way,double Cm,int64 Ms,int64 TransferBp)
        {
#if WITH_DEV_AUTOMATION_TESTS
            ALDCombatDirector* Combat=CombatOf(PC);
            FString Why;
            const bool bDone=Combat&&Victim&&Holder&&Combat->DevKnockback(*Victim,*Holder,Way,Cm,Ms,TransferBp,Why);
            Check(bDone,TEXT("the push goes through the server's knockback"),Why);
#endif
        };
        // 1-3: the pushed body is a camp member, the own body the pusher standing off to the side (a push on the own body
        // interrupts its spray, which only a gameplay permit may commit, and the peaceful room turns away a member's push).
        // 1. A long push across open ground (12 m clear): lift, lean, trail and the landing.
        Group=TEXT("knock_open");
        Wait(.2,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            if(!FindMemberRun(PC,1300.,1300.,false)){SkipCell(TEXT("no camp member with 13 m of open ground"));return;}
            GoTo(PC,MechPoint+MechDir*400.+FVector::CrossProduct(MechDir,FVector::UpVector)*320.);
        });
        Wait(1.,nullptr);
        Clip(TEXT("m01_knock_open"),26,[this,Push](ALDPlayerController& PC){Push(PC,MechOther.Get(),SelfOf(PC),MechDir,800.,500,0);});
        // 2. Into a wall 3-6 m away: the slam at the contact (debris, hold, kick).
        Group=TEXT("knock_wall");
        Wait(.2,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            // A concrete wall first, so the slam shows its chips; any wall when none stands in reach.
            if(!FindMemberRun(PC,300.,600.,true,true)&&!FindMemberRun(PC,300.,600.,true)){SkipCell(TEXT("no camp member 3-6 m from a wall"));return;}
            GoTo(PC,MechPoint+MechDir*300.+FVector::CrossProduct(MechDir,FVector::UpVector)*320.);
        });
        Wait(1.,nullptr);
        Clip(TEXT("m02_knock_wall"),22,[this,Push](ALDPlayerController& PC){Push(PC,MechOther.Get(),SelfOf(PC),MechDir,800.,500,0);});
        // 3. One camp member into another, the push handed on to it (push_transfer 70%).
        Group=TEXT("knock_body");
        Wait(.2,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            if(!FindMemberPair(PC)){SkipCell(TEXT("no two camp members 1.5-5 m apart"));return;}
            GoTo(PC,MechPoint+MechDir*350.+FVector::CrossProduct(MechDir,FVector::UpVector)*320.);
        });
        Wait(1.,nullptr);
        Clip(TEXT("m03_knock_body"),22,[this,Push](ALDPlayerController& PC){Push(PC,MechOther.Get(),SelfOf(PC),MechDir,700.,450,7000);});
        // 3b. Mechanics phase 2: the same crash with no card, the baseline carry (COMBAT.BodyCarryRatio) handing on its share.
        Group=TEXT("knock_carry");
        Wait(.2,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            if(!FindMemberPair(PC)){SkipCell(TEXT("no two camp members 1.5-5 m apart"));return;}
            GoTo(PC,MechPoint+MechDir*350.+FVector::CrossProduct(MechDir,FVector::UpVector)*320.);
        });
        Wait(1.,nullptr);
        Clip(TEXT("m03_knock_carry"),22,[this,Push](ALDPlayerController& PC){Push(PC,MechOther.Get(),SelfOf(PC),MechDir,700.,450,0);});
        // 4. A wall from the own Q: rising, standing (own bars), struck by a camp member, then running out.
        Group=TEXT("wall");
        Fresh();
        Card(TEXT("build_wall"),0);
        Wait(.3,[this](ALDPlayerController& PC){if(FindSpot(PC,0.,900.,false)){GoTo(PC,MechPoint);}});
        Wait(1.,nullptr);
        Clip(TEXT("m04_wall_rise"),10,[this](ALDPlayerController& PC)
        {MechPoint=Feet(PC)+ScreenUp(PC)*350.;Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Add(TEXT("m04_wall_standing.png"),.5,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();});
        Clip(TEXT("m04_wall_hit"),8,[this](ALDPlayerController& PC)
        {
#if WITH_DEV_AUTOMATION_TESTS
            FString Why;ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Other=NearestOther(PC);
            Check(Combat&&Other&&Combat->DevStrikeCreations(*Other,MechPoint,120.,4000,Why),TEXT("a camp member strikes the wall"),Why);
#endif
        });
        Wait(3.8,nullptr);
        Clip(TEXT("m04_wall_expire"),36,nullptr);
        // A wall another seat raised: the own wall handed to a camp member (ALDCombatDirector::DevHandWallTo), its bars in the
        // hostile tint, then struck.
        Group=TEXT("wall_enemy");
        Fresh();
        Card(TEXT("build_wall"),0);
        Wait(.6,[this](ALDPlayerController& PC)
        {MechPoint=Feet(PC)+ScreenUp(PC)*350.;Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Wait(.6,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
#if WITH_DEV_AUTOMATION_TESTS
            FString Why;ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Other=NearestOther(PC);
            Check(Combat&&Other&&SelfOf(PC)&&Combat->DevHandWallTo(*SelfOf(PC),*Other,Why),TEXT("the wall passes to a camp member"),Why);
#endif
        });
        Add(TEXT("m04_wall_enemy.png"),.6,-1,nullptr);
        Clip(TEXT("m04_wall_enemy_hit"),8,[this](ALDPlayerController& PC)
        {
#if WITH_DEV_AUTOMATION_TESTS
            FString Why;ALDCombatDirector* Combat=CombatOf(PC);
            Check(Combat&&SelfOf(PC)&&Combat->DevStrikeCreations(*SelfOf(PC),MechPoint,120.,4000,Why),TEXT("the own body strikes the hostile wall"),Why);
#endif
        });
        // A wall another seat raises, as the others see its rise: handed to a camp member the moment it is laid (its rise
        // warning then shows in the hostile tint), every frame of the rise recorded.
        Group=TEXT("wall_enemy_rise");
        Fresh();
        Card(TEXT("build_wall"),0);
        Wait(.3,[this](ALDPlayerController& PC){if(FindSpot(PC,0.,900.,false)){GoTo(PC,MechPoint);}MechOther=NearestOther(PC);});
        Wait(1.,nullptr);
        Clip(TEXT("m04_wall_enemy_rise"),14,[this](ALDPlayerController& PC)
        {
            if(!MechOther.IsValid()){SkipCell(TEXT("no camp member to hand the wall to"));return;}
            MechPoint=Feet(PC)+ScreenUp(PC)*350.;HandOnAppear(false);
            Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();
        });
        Wait(.3,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            const TSharedPtr<FJsonValue> Handed=Facts->TryGetField(Cell+TEXT("_handed"));
            Check(Handed.IsValid()&&Handed->AsNumber()>0.,TEXT("the rising wall passes to a camp member"));
        });
        // 5. The spring trap (Mechanics phase 2): a camp member pushed 3.2 m over empty ground onto the
        // trap, launched square to its push along the trap's arrow (the own throw), the framing camera over the trap and the
        // launch so the armed plate with its arrow, the plate springing along the launch and the flying body all stay in frame.
        Group=TEXT("trap");
        Fresh();
        Card(TEXT("build_mine"),0);
        Wait(.3,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            if(!FindTrapScene(PC)){SkipCell(TEXT("no camp member with clear ground 3.2 m off and 7 m of launch"));return;}
            GoTo(PC,MechStand);
        });
        Wait(1.,nullptr);
        Wait(.25,[this](ALDPlayerController& PC)
        {
            FrameOn(PC,MechPoint+MechLaunch*180.,2050.f);
            Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();
        });
        Add(TEXT("m05_trap_placed.png"),.2,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();});
        Add(TEXT("m05_trap_armed.png"),.6,-1,[this](ALDPlayerController& PC)
        {
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);
            FVector TrapCentre=FVector::ZeroVector,Launch=FVector::ZeroVector;bool bSprung=false;
            const bool bThere=Combat&&Self&&Combat->DevOwnTrap(*Self,TrapCentre,Launch,bSprung);
            Check(bThere&&!bSprung,TEXT("the own trap lies armed"));
            if(bThere)
            {
                MechPoint=TrapCentre;
                Facts->SetStringField(TEXT("trap_launch"),Launch.ToString());
                Facts->SetNumberField(TEXT("trap_launch_vs_throw_deg"),FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
                    FVector::DotProduct(Launch.GetSafeNormal2D(),MechLaunch),-1.,1.))));
                Check(InFrame(PC,TrapCentre,.08),TEXT("the armed trap stands in the frame"));
            }
        });
        Clip(TEXT("m05_trap_trip"),40,[this,Push](ALDPlayerController& PC)
        {
            ALDCharacter* Other=MechOther.Get();
            if(!Other){return;}
            const FVector Way=FVector(MechPoint-FootOf(*Other)).GetSafeNormal2D();
            Push(PC,Other,SelfOf(PC),Way,FVector::Dist2D(MechPoint,FootOf(*Other))+60.,400,0);
        });
        Wait(.1,[this](ALDPlayerController& PC)
        {
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);
            FVector TrapCentre=FVector::ZeroVector,Launch=FVector::ZeroVector;bool bSprung=false;
            const bool bArmed=Combat&&Self&&Combat->DevOwnTrap(*Self,TrapCentre,Launch,bSprung)&&!bSprung;
            Check(!bArmed,TEXT("the pushed member sets the own trap off"));
        });
        // 5b. The same trap as another seat's (enemy view): the own trap handed to a camp member once armed, then the own body,
        // no longer peaceful, stepped onto it and launched along the hostile arrow.
        Group=TEXT("trap_enemy");
        Fresh();
        Card(TEXT("build_mine"),0);
        Wait(.3,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            if(!FindSpot(PC,0.,900.,false,true)){SkipCell(TEXT("no 9 m open run with nobody in the way"));return;}
            GoTo(PC,MechPoint);MechOther=NearestOther(PC);
        });
        Wait(1.,nullptr);
        // Settled past the throw's windup (about 0.4 s): the trap lies there before it is handed on.
        Wait(.7,[this](ALDPlayerController& PC)
        {
            MechLaunch=MechDir;MechPoint=Feet(PC)+MechDir*330.;
            Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();
        });
        Wait(.6,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);ALDCharacter* Other=MechOther.Get();
            FVector TrapCentre=FVector::ZeroVector,Launch=FVector::ZeroVector;bool bSprung=false;
            if(Combat&&Self&&Combat->DevOwnTrap(*Self,TrapCentre,Launch,bSprung)){MechPoint=TrapCentre;}
            Check(Combat&&Self&&Other&&Combat->DevHandCreationsTo(*Self,*Other)>0,TEXT("the armed trap passes to a camp member"));
            FrameOn(PC,MechPoint+MechLaunch*150.,2050.f);
        });
        Add(TEXT("m05_trap_enemy_armed.png"),.5,-1,nullptr);
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPeaceful,0);});
        Clip(TEXT("m05_trap_enemy_trip"),36,[this](ALDPlayerController& PC){GoTo(PC,MechPoint);});
        Wait(.4,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPeaceful,1);});
        // 6. A tape laid across the screen half way to a camp member up the screen (both posts in the gameplay frame), the
        // member shoved down over it.
        Group=TEXT("tape");
        Fresh();
        Card(TEXT("build_tape"),0);
        Wait(.3,[this](ALDPlayerController& PC){PC.CancelArmedCombat();if(!FaceMemberUp(PC,500.)){SkipCell(TEXT("no camp member with 6 m of open ground below it"));}});
        Wait(1.,nullptr);
        Clip(TEXT("m06_tape_lay"),10,[this](ALDPlayerController& PC)
        {
            ALDCharacter* Other=MechOther.Get();
            if(!Other){return;}
            MechDir=FVector(FootOf(*Other)-Feet(PC)).GetSafeNormal2D();
            MechPoint=Feet(PC)+MechDir*FMath::Min(250.,FVector::Dist2D(FootOf(*Other),Feet(PC))*.5);
            Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();
        });
        Wait(.4,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);
            FVector PostA,PostB;
            const bool bLaid=Combat&&Self&&Combat->DevOwnTape(*Self,PostA,PostB);
            Check(bLaid,TEXT("the own tape is laid"));
            if(bLaid)
            {
                Facts->SetStringField(TEXT("tape_posts"),PostA.ToString()+TEXT(" | ")+PostB.ToString());
                Check(InFrame(PC,PostA+FVector(0,0,60.))&&InFrame(PC,PostB+FVector(0,0,60.)),TEXT("both tape posts stand in the gameplay frame"));
            }
        });
        Clip(TEXT("m06_tape_trip"),20,[this,Push](ALDPlayerController& PC)
        {
            ALDCharacter* Other=MechOther.Get();
            if(!Other){return;}
            const FVector Way=FVector(MechPoint-FootOf(*Other)).GetSafeNormal2D();
            Push(PC,Other,SelfOf(PC),Way,FVector::Dist2D(MechPoint,FootOf(*Other))+90.,400,0);
        });
        // 6b. The tape as another seat lays it (enemy view): handed to the camp member the moment it is laid, its laying
        // warning in the hostile tint.
        Group=TEXT("tape_enemy");
        Fresh();
        Card(TEXT("build_tape"),0);
        Wait(.3,[this](ALDPlayerController& PC){PC.CancelArmedCombat();if(!FaceMemberUp(PC,500.)){SkipCell(TEXT("no camp member with 6 m of open ground below it"));}});
        Wait(1.,nullptr);
        Clip(TEXT("m06_tape_enemy_lay"),12,[this](ALDPlayerController& PC)
        {
            ALDCharacter* Other=MechOther.Get();
            if(!Other){return;}
            MechDir=FVector(FootOf(*Other)-Feet(PC)).GetSafeNormal2D();
            MechPoint=Feet(PC)+MechDir*FMath::Min(250.,FVector::Dist2D(FootOf(*Other),Feet(PC))*.5);
            HandOnAppear(true);
            Aim(PC,MechPoint);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();
        });
        Wait(.3,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            const TSharedPtr<FJsonValue> Handed=Facts->TryGetField(Cell+TEXT("_handed"));
            Check(Handed.IsValid()&&Handed->AsNumber()>0.,TEXT("the laid tape passes to a camp member"));
        });
        // 7. A wall, then a stake of a later release linked to it (the violet link line); then the stake and line close up,
        // own, and once more handed to a camp member (the hostile pennants).
        Group=TEXT("stake_link");
        Fresh();
        Card(TEXT("build_wall"),0);
        Card(TEXT("build_gang"),0);
        Wait(.3,[this](ALDPlayerController& PC){if(FindSpot(PC,0.,900.,false)){GoTo(PC,MechPoint);}MechOther=NearestOther(PC);});
        Wait(1.,nullptr);
        Wait(.6,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenUp(PC)*300.-ScreenRight(PC)*200.);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Clip(TEXT("m07_stake_link"),10,[this](ALDPlayerController& PC)
        {
            MechPoint=Feet(PC)+ScreenUp(PC)*300.+ScreenRight(PC)*25.;
            PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenUp(PC)*300.+ScreenRight(PC)*250.);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();
        });
        Add(TEXT("m07_stake_own.png"),.5,-1,[this](ALDPlayerController& PC){PC.CancelArmedCombat();FrameOn(PC,MechPoint,1500.f);});
        Wait(.1,[this](ALDPlayerController& PC)
        {
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);ALDCharacter* Other=MechOther.Get();
            Check(Combat&&Self&&Other&&Combat->DevHandCreationsTo(*Self,*Other)>0,TEXT("the stake and wall pass to a camp member"));
        });
        Add(TEXT("m07_stake_enemy.png"),.5,-1,nullptr);
        // 8. A chain (传染) from the own E onto camp members, in each element (electric keeps its own arc); the plain chain
        // close up.
        struct FInk{const TCHAR* Name;const TCHAR* Card;};
        // Water first: the later cells' blasts can leave a member dead, and water's link needs both alive.
        static const FInk Inks[]={{TEXT("water"),TEXT("build_soak")},{TEXT("plain"),nullptr},{TEXT("fire"),TEXT("build_blaze")},
            {TEXT("shock"),TEXT("build_spark")},{TEXT("chill"),TEXT("build_frost")},{TEXT("rot"),TEXT("build_rot")}};
        for(const FInk& Ink:Inks)
        {
            Group=FString(TEXT("chain_"))+Ink.Name;
            const bool bZoom=Ink.Card==nullptr;
            Fresh();
            Card(TEXT("build_contagion"),2);
            if(Ink.Card){Card(Ink.Card,2);}
            // Two camp members 4.3 m apart (the second shoved out to that gap when closer), the own body to the side of the
            // first so both and the link between them stay in frame.
            Wait(.3,[this](ALDPlayerController& PC)
            {
                PC.CancelArmedCombat();
                MechSecond.Reset();
                if(!FindMemberPair(PC)){SkipCell(TEXT("no two camp members 1.5-5 m apart"));return;}
                for(ALDCharacter* Member:Others(PC))
                {
                    if(Member!=MechOther.Get()&&FVector::Dist2D(FootOf(*Member),MechPoint+MechDir*10.)<520.
                        &&FVector::DotProduct(FVector(FootOf(*Member)-MechPoint).GetSafeNormal2D(),MechDir)>.9){MechSecond=Member;break;}
                }
                GoTo(PC,MechPoint-FVector::CrossProduct(MechDir,FVector::UpVector)*380.-MechDir*80.);
            });
            Wait(1.,nullptr);
            Wait(.6,[this,Push](ALDPlayerController& PC)
            {
                ALDCharacter* First=MechOther.Get();
                ALDCharacter* Second=MechSecond.Get();
                if(!First||!Second){return;}
                const double Gap=FVector::Dist2D(FootOf(*First),FootOf(*Second));
                if(Gap<400.){Push(PC,Second,SelfOf(PC),FVector(FootOf(*Second)-FootOf(*First)).GetSafeNormal2D(),430.-Gap,250,0);}
            });
            Clip(FString::Printf(TEXT("m08_chain_%s"),Ink.Name),36,[this,bZoom](ALDPlayerController& PC)
            {
                ALDCharacter* Other=MechOther.Get();
                if(!Other){return;}
                if(bZoom)
                {
                    const ALDCharacter* Second=MechSecond.Get();
                    FrameOn(PC,Second?(FootOf(*Other)+FootOf(*Second))*.5:FootOf(*Other),1500.f);
                }
                Aim(PC,FootOf(*Other));
                PC.ActivateCombatEntry(ELDCombatEntry::E);PC.ConfirmArmedCombat();
            });
        }
        // 9. Flights: 弹弹乐 off the map's own geometry 3.5-6.5 m away (framed over the way out and back), 回旋镖 out and back,
        // an enemy flight sent back by the own board.
        Group=TEXT("flight_bounce");
        Fresh();
        // E as the directional flight (an earlier cell may have left it locked or thrown: then it never flies, the cell's
        // vanished bounce of Mechanics phase 1).
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetSkill,0,FName(TEXT("craft_e_directional")),2);});
        Card(TEXT("build_bouncy"),2);
        // The wall inside E's 8 m reach less its 55 cm radius (a wall 8-9 m off was past the flight's end: the phase 1 cell's
        // flight ran out before it ever met the wall).
        Wait(.3,[this](ALDPlayerController& PC)
        {
            if(!FindSpot(PC,350.,650.,true,true)){SkipCell(TEXT("no wall 3.5-6.5 m off with nobody in the way"));return;}
            bool bGround=false;
            MechRun=PC.GetWorld()?ClearRun(*PC.GetWorld(),MechPoint,MechDir,850.,bGround):500.;
            GoTo(PC,MechPoint);
        });
        Wait(1.,nullptr);
        Clip(TEXT("m09_flight_bounce"),20,[this](ALDPlayerController& PC)
        {
            Facts->SetNumberField(TEXT("flight_bounce_wall_cm"),MechRun);
            FrameOn(PC,Feet(PC)+MechDir*(MechRun*.55),1850.f);
            Aim(PC,Feet(PC)+MechDir*800.);PC.ActivateCombatEntry(ELDCombatEntry::E);PC.ConfirmArmedCombat();
        });
        // 9b. Mechanics phase 2: a bouncy flight off the own wall (every wall turns it).
        Group=TEXT("bounce_wall");
        Fresh();
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetSkill,0,FName(TEXT("craft_e_directional")),2);});
        Card(TEXT("build_wall"),0);
        Card(TEXT("build_bouncy"),2);
        Wait(.3,[this](ALDPlayerController& PC){if(!FindSpot(PC,0.,900.,false,true)){SkipCell(TEXT("no open run"));return;}GoTo(PC,MechPoint);});
        Wait(1.,nullptr);
        Wait(.6,[this](ALDPlayerController& PC)
        {Aim(PC,Feet(PC)+MechDir*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Wait(.5,[](ALDPlayerController& PC){PC.CancelArmedCombat();});
        Clip(TEXT("m13_bounce_wall"),18,[this](ALDPlayerController& PC)
        {Aim(PC,Feet(PC)+MechDir.RotateAngleAxis(25.,FVector::UpVector)*800.);PC.ActivateCombatEntry(ELDCombatEntry::E);PC.ConfirmArmedCombat();});
        Group=TEXT("flight_return");
        Fresh();
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetSkill,0,FName(TEXT("craft_e_directional")),2);});
        Card(TEXT("build_boomerang"),2);
        Wait(.3,[this](ALDPlayerController& PC){if(!FindSpot(PC,0.,1100.,false)){SkipCell(TEXT("no open run"));return;}GoTo(PC,MechPoint);});
        Wait(1.,nullptr);
        Clip(TEXT("m10_flight_return"),26,[this](ALDPlayerController& PC)
        {Aim(PC,Feet(PC)+MechDir*900.);PC.ActivateCombatEntry(ELDCombatEntry::E);PC.ConfirmArmedCombat();});
        // 11. The own board (反弹板) set 40 degrees off a camp member: an enemy flight comes in 35 degrees off its face and
        // mirrors off it as the own one, then the member is pushed at the board and mirrors off it too (an angled strip, framed
        // over the board).
        Group=TEXT("board_reflect");
        Fresh();
        Card(TEXT("build_escort"),1);
        Wait(.3,[this](ALDPlayerController& PC){PC.CancelArmedCombat();if(!FindBoardScene(PC)){SkipCell(TEXT("no camp member with open ground round the board"));return;}GoTo(PC,MechStand);});
        Wait(1.,nullptr);
        Wait(.3,[this](ALDPlayerController& PC){Aim(PC,Feet(PC)+MechFace*300.);PC.PressSkill(ELDCombatEntry::W);});
        Wait(.3,[this](ALDPlayerController& PC)
        {
            Check(ReadBoard(PC),TEXT("the own board stands"));
            Facts->SetStringField(TEXT("board_own"),MechBoard.ToString()+TEXT(" normal ")+MechFace.ToString());
            FrameOn(PC,MechBoard+MechFace*120.,1750.f);
        });
        Clip(TEXT("m11_board_reflect"),14,[this](ALDPlayerController& PC)
        {
            FString Why;ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Other=MechOther.IsValid()?MechOther.Get():NearestOther(PC);
            FVector Way=FVector::ZeroVector;
            Check(Combat&&Other&&SelfOf(PC)&&Combat->DevLaunchFlightAtBoard(*Other,*SelfOf(PC),Why,35.,&Way),TEXT("a flight comes at the own board at an angle"),Why);
            Facts->SetNumberField(TEXT("board_flight_incidence_deg"),FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(Way,MechFace)),0.,1.))));
        });
        Clip(TEXT("m11_board_body"),16,[this,Push](ALDPlayerController& PC)
        {
            ALDCharacter* Other=MechOther.Get();
            if(!Other){return;}
            const FVector Way=FVector(MechBoard-FootOf(*Other)).GetSafeNormal2D();
            Facts->SetNumberField(TEXT("board_body_incidence_deg"),FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(Way,MechFace)),0.,1.))));
            Push(PC,Other,SelfOf(PC),Way,FVector::Dist2D(MechBoard,FootOf(*Other))+120.,450,0);
        });
        Wait(.2,[this](ALDPlayerController& PC)
        {
            LogFacts();
            Check(LogLines(TEXT("LD_COMBAT_BOARD_REBOUND"))>0,TEXT("the pushed member mirrors off the own board"));
        });
        // 11b. A board another seat stands (enemy view): the own board handed to a camp member, the own flight mirrored off it.
        Group=TEXT("board_enemy");
        Fresh();
        Card(TEXT("build_escort"),1);
        Wait(.3,[this](ALDPlayerController& PC){PC.CancelArmedCombat();if(!FindBoardScene(PC)){SkipCell(TEXT("no camp member with open ground round the board"));return;}GoTo(PC,MechStand);});
        Wait(1.,nullptr);
        Wait(.3,[this](ALDPlayerController& PC){Aim(PC,Feet(PC)+MechFace*300.);PC.PressSkill(ELDCombatEntry::W);});
        Wait(.3,[this](ALDPlayerController& PC)
        {
            Check(ReadBoard(PC),TEXT("the own board stands"));
            ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Self=SelfOf(PC);ALDCharacter* Other=MechOther.Get();
            Check(Combat&&Self&&Other&&Combat->DevHandCreationsTo(*Self,*Other)>0,TEXT("the board passes to a camp member"));
            FrameOn(PC,MechBoard+MechFace*120.,1750.f);
        });
        Clip(TEXT("m11_board_enemy"),14,[this](ALDPlayerController& PC)
        {
            FString Why;ALDCombatDirector* Combat=CombatOf(PC);ALDCharacter* Other=MechOther.Get();
            Check(Combat&&Other&&SelfOf(PC)&&Combat->DevLaunchFlightAtBoard(*SelfOf(PC),*Other,Why,35.),TEXT("the own flight comes at the hostile board"),Why);
        });
        // 11c. Mechanics closing: the own E flight (a real cast) mirrored off the own board, from a spot beside the board so it
        // meets the face at an angle.
        Group=TEXT("board_own_flight");
        Fresh();
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetSkill,0,FName(TEXT("craft_e_directional")),2);});
        Card(TEXT("build_escort"),1);
        Wait(.3,[this](ALDPlayerController& PC){PC.CancelArmedCombat();if(!FindBoardScene(PC)){SkipCell(TEXT("no camp member with open ground round the board"));return;}GoTo(PC,MechStand);});
        Wait(1.,nullptr);
        Wait(.3,[this](ALDPlayerController& PC){Aim(PC,Feet(PC)+MechFace*300.);PC.PressSkill(ELDCombatEntry::W);});
        Wait(.3,[this](ALDPlayerController& PC)
        {
            Check(ReadBoard(PC),TEXT("the own board stands"));
            FrameOn(PC,MechBoard,1750.f);
            // Off to one side of the board's face: the shot back at the board meets it about 45 degrees off its normal.
            const FVector Side=FVector::CrossProduct(MechFace,FVector::UpVector);
            GoTo(PC,MechBoard-MechFace*220.+Side*220.);
        });
        Wait(.8,nullptr);
        // The armed aim first: its path turns off the own board.
        Add(TEXT("m16_board_own_flight_aim.png"),.5,-1,[this](ALDPlayerController& PC)
        {
            const FVector Way=FVector(MechBoard-Feet(PC)).GetSafeNormal2D();
            Facts->SetNumberField(TEXT("board_own_flight_incidence_deg"),FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(Way,MechFace)),0.,1.))));
            Aim(PC,MechBoard+Way*200.);PC.ActivateCombatEntry(ELDCombatEntry::E);
        });
        Clip(TEXT("m16_board_own_flight"),20,[](ALDPlayerController& PC){PC.ConfirmArmedCombat();});
        Wait(.3,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();LogFacts();
            Check(LogLines(TEXT("LD_COMBAT_REFLECT"))>0,TEXT("the own flight mirrors off the own board"));
        });
        // 17. The reflect window (打回去 on Q, a real cast): the worn ring while the window is open, then gone.
        Group=TEXT("reflect_window");
        Fresh();
        Card(TEXT("build_hit_back"),0);
        Wait(.3,[this](ALDPlayerController& PC){if(FindSpot(PC,0.,900.,false)){GoTo(PC,MechPoint);}});
        Wait(1.,nullptr);
        Wait(.2,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenUp(PC)*300.);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Add(TEXT("m17_reflect_window_open.png"),.15,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();});
        Add(TEXT("m17_reflect_window_open_b.png"),.2,-1,nullptr);
        Add(TEXT("m17_reflect_window_closed.png"),1.4,-1,nullptr);
        // 18. Thorns (扎手 on the body): the room no longer peaceful and camp members striking back, the own Q on the nearest
        // member; its blow back on the own body returns thorn damage to it (the rust-red burst on the member).
        Group=TEXT("thorns");
        Fresh();
        Card(TEXT("card_spiky_hide"),4);
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPeaceful,0);});
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPracticeSparring,1);});
        Wait(.3,[this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            ALDCharacter* Other=NearestOther(PC);
            if(!Other){SkipCell(TEXT("no camp member to strike back"));return;}
            MechOther=Other;
            GoTo(PC,FootOf(*Other)+ScreenRight(PC)*260.);
        });
        Wait(1.,[this](ALDPlayerController& PC){if(ALDCharacter* Other=MechOther.Get()){FrameOn(PC,FootOf(*Other),1500.f);}});
        // A dense strip (2.5 s of game time at 1/60 s): the members' blows back land at no fixed moment.
        Clip(TEXT("m18_thorns"),150,[this](ALDPlayerController& PC)
        {if(ALDCharacter* Other=MechOther.Get()){Aim(PC,FootOf(*Other));PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();}});
        Wait(.1,[this](ALDPlayerController& PC)
        {
            LogFacts();
            Check(LogLines(TEXT("LD_COMBAT_THORN_RETURN"))>0,TEXT("a camp member's blow returns thorn damage"));
        });
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPracticeSparring,0);});
        Wait(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPeaceful,1);});
        Wait(.3,[](ALDPlayerController& PC){PC.CancelArmedCombat();Dev(PC,ELDDevTestOp::ClearCards,0);});
    }
    struct FShot
    {
        FString Name;
        double Settle=.6;
        // -1: no check; 0: no decal may show; >0: at least this many.
        int32 Decals=-1;
        TFunction<void(ALDPlayerController&)> Setup;
        // The fast check's cell this shot belongs to (CaptureAimPreview.ps1 -Only); empty: none.
        FString Cell;
    };
    TArray<FShot> Plan;
    bool RunPlan(ALDPlayerController& PC,UWorld& World,double Now)
    {
        if(Shot>=Plan.Num()){return false;}
        FShot& Next=Plan[Shot];
        if(Step==0)
        {
            // Every cell starts on a clean field.
            if(!Next.Cell.IsEmpty()&&Next.Cell!=Cell){ClearField(PC,Next.Cell);}
            BeginCell(Next.Cell);
            if(Next.Setup&&!CellSkipped()){Next.Setup(PC);}
            Due=Now+Next.Settle;Step=1;return true;
        }
        if(Now<Due){return true;}
        // A pause between shots captures nothing.
        if(Next.Name.IsEmpty()||CellSkipped()){Step=0;++Shot;return Shot<Plan.Num();}
        if(!bCapturing)
        {
            HideRestricted(World);
            if(Next.Decals>=0)
            {
                bool bLive=false;
                const int32 Shown=DecalsShown(World,bLive,Next.Decals==0);
                Check(Next.Decals==0?Shown==0:(bLive&&Shown>=Next.Decals),Next.Name+TEXT(": the aim decals"),
                    FString::Printf(TEXT("live=%d shown=%d wanted=%d"),bLive?1:0,Shown,Next.Decals));
            }
        }
        if(Capture(Next.Name)){return true;}
        Step=0;++Shot;
        return Shot<Plan.Num();
    }
    void BuildPlan()
    {
        Plan.Reset();
        FString Group;
        const auto Add=[this,&Group](const TCHAR* Name,double Settle,int32 Decals,TFunction<void(ALDPlayerController&)> Setup)
        {
            if(!Wanted(Group)){return;}
            FShot& Each=Plan.AddDefaulted_GetRef();Each.Name=Name;Each.Settle=Settle;Each.Decals=Decals;Each.Setup=MoveTemp(Setup);Each.Cell=Group;
        };
        Group=TEXT("idle");
        Add(TEXT("00_Idle_NoRings.png"),.8,0,[](ALDPlayerController& PC){PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*400.);});
        Group=TEXT("q_fan");
        Add(TEXT("01_Q_Fan_Near.png"),.6,3,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenRight(PC)*230.);PC.ActivateCombatEntry(ELDCombatEntry::Q);});
        Add(TEXT("02_Q_Fan_Far.png"),.6,3,[this](ALDPlayerController& PC)
        {
            Aim(PC,Feet(PC)+ScreenRight(PC)*600.);
            // The landings, the main one's tether and the range ring are targeting decals.
            bool bLive=false;
            const int32 Shown=DecalsShown(*PC.GetWorld(),bLive);
            Check(bLive&&Shown>=4,TEXT("02: the landings, tether and range ring are laid"),FString::Printf(TEXT("live=%d decals=%d"),bLive?1:0,Shown));
        });
        Add(TEXT("03_Q_Fan_Overreach.png"),.6,1,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenRight(PC)*900.+ScreenUp(PC)*120.);});
        Group=TEXT("e_corridor");
        Add(TEXT("04_E_Corridor.png"),.6,2,[](ALDPlayerController& PC)
        {PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*500.+ScreenUp(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::E);});
        Group=TEXT("attack_move");
        Add(TEXT("05_AttackMove.png"),.6,1,[](ALDPlayerController& PC){PC.CancelArmedCombat();PC.ArmAttackMove();});
        // Q thrown 450 cm off (a 212 ms windup: the Cobalt gather), its windup and its release.
        Group=TEXT("q_cast");
        Add(TEXT("06_Q_Cast_Windup.png"),.0,-1,[](ALDPlayerController& PC)
        {PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Add(TEXT("07_Q_Cast_Release.png"),.32,-1,nullptr);
        // W self (150 ms) fired on its press once Q is done: the press flash of its area, then the nova on its release.
        Group=TEXT("w_self");
        Add(TEXT(""),1.2,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenUp(PC)*300.);});
        Add(TEXT("08_W_Self_Press.png"),.06,1,[this](ALDPlayerController& PC){PC.PressSkill(ELDCombatEntry::W);LastShieldAt=FPlatformTime::Seconds();});
        Add(TEXT("09_W_Self_Release.png"),.2,-1,nullptr);
        Group=TEXT("cone");
        Add(TEXT("12_Cone_Warning.png"),.5,1,[](ALDPlayerController& PC){PC.CancelArmedCombat();ShowCone(PC,true);});
        // A lock out of reach (the HUD lays it when the locked unit stands beyond the skill's range): the reticle's invalid look.
        Group=TEXT("reticle_invalid");
        Add(TEXT("12b_Reticle_Invalid.png"),.5,1,[](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();ShowCone(PC,false);
            if(!PC.HUDUI){return;}
            LDAimDecal::FMark Lock;Lock.Kind=LDAimDecal::EKind::Lock;Lock.At=Feet(PC)+ScreenRight(PC)*520.+FVector(0,0,3);Lock.RadiusCm=58.f;
            Lock.Ink=LDInk::AimOutOfRange;Lock.bValid=false;Lock.bArc=true;Lock.From=Feet(PC);
            PC.HUDUI->DevAimMarks.Add(Lock);
        });
        // Own against threat (round 4): the own area in each colour (white, then the five elements) above the same area as a
        // threat 35 % into its warning, column by column, so their hue and shape are compared side by side; below them the
        // white (no element) look of each delivery (a thrown landing, a self area, a corridor and a lock). Then the white row
        // and a fire / threat pair again standing in shade, and back.
        Group=TEXT("palette");
        Add(TEXT("12c_Own_Vs_Threat.png"),.6,6,[](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();ShowCone(PC,false);
            if(!PC.HUDUI){return;}
            // Pairs (own left, the threat right of it) two to a row, three rows, on the paving right of the caster.
            for(int32 Column=0;Column<6;++Column)
            {
                const FVector At=Feet(PC)+ScreenRight(PC)*(230.+370.*(Column%2))+ScreenUp(PC)*(330.-210.*(Column/2))+FVector(0,0,3);
                LDAimDecal::FMark Own;Own.Kind=LDAimDecal::EKind::Area;Own.At=At;Own.RadiusCm=72.f;
                Own.Ink=FLinearColor(1.f,1.f,1.f,.95f);Own.Element=int8(Column);
                PC.HUDUI->DevAimMarks.Add(Own);
                LDAimDecal::FMark Threat=Own;Threat.At=At+ScreenRight(PC)*165.;Threat.Ink=LDAimDecal::ThreatInk(.95f);Threat.Element=-1;
                Threat.bThreat=true;Threat.Progress=.35f;
                PC.HUDUI->DevAimMarks.Add(Threat);
            }
            LayWhiteRow(PC,Feet(PC)+ScreenRight(PC)*380.-ScreenUp(PC)*330.);
        });
        // Shade: the sun switched off for one still (the sky light alone, as paving in shadow is lit), then back on.
        Add(TEXT(""),.6,-1,[this](ALDPlayerController& PC)
        {
            if(PC.HUDUI){PC.HUDUI->DevAimMarks.Reset();}
            SunsOff.Reset();
            for(TActorIterator<ADirectionalLight> It(PC.GetWorld());It;++It)
            {
                ULightComponent* Light=It->GetLightComponent();
                if(Light&&Light->IsVisible()){Light->SetVisibility(false);SunsOff.Add(Light);}
            }
            Facts->SetNumberField(TEXT("palette_suns_off"),SunsOff.Num());
        });
        Add(TEXT("12d_White_Shade.png"),.4,4,[](ALDPlayerController& PC)
        {
            if(!PC.HUDUI){return;}
            for(int32 Column=0;Column<2;++Column)
            {
                const FVector At=Feet(PC)+ScreenRight(PC)*(230.+370.*Column)+ScreenUp(PC)*330.+FVector(0,0,3);
                LDAimDecal::FMark Own;Own.Kind=LDAimDecal::EKind::Area;Own.At=At;Own.RadiusCm=72.f;
                Own.Ink=FLinearColor(1.f,1.f,1.f,.95f);Own.Element=int8(Column);
                PC.HUDUI->DevAimMarks.Add(Own);
                LDAimDecal::FMark Threat=Own;Threat.At=At+ScreenRight(PC)*165.;Threat.Ink=LDAimDecal::ThreatInk(.95f);Threat.Element=-1;
                Threat.bThreat=true;Threat.Progress=.35f;
                PC.HUDUI->DevAimMarks.Add(Threat);
            }
            LayWhiteRow(PC,Feet(PC)+ScreenRight(PC)*380.-ScreenUp(PC)*330.);
        });
        Add(TEXT(""),.3,-1,[this](ALDPlayerController& PC)
        {
            if(PC.HUDUI){PC.HUDUI->DevAimMarks.Reset();}
            for(const TWeakObjectPtr<ULightComponent>& Light:SunsOff){if(Light.IsValid()){Light->SetVisibility(true);}}
            SunsOff.Reset();
        });
        Group=TEXT("objectives");
        Add(TEXT("13_Airdrop_And_Circle.png"),1.,-1,[this](ALDPlayerController& PC){ShowCone(PC,false);ShowObjectives(PC,true);});
        Add(TEXT(""),.1,-1,[this](ALDPlayerController& PC){ShowObjectives(PC,false);});
        const int32 BeforeMechanics=Plan.Num();
        AddMechanicCells(Add,Group);
        // After the mechanics cells the build, the E skill, the peace and the street spot are put back as the setup left them
        // (Q's 天女散花, W's 护身), on a clean field, so the sequences that follow see what they always saw.
        if(Plan.Num()>BeforeMechanics)
        {
            const auto Restore=[this](double Settle,TFunction<void(ALDPlayerController&)> Do)
            {FShot& Each=Plan.AddDefaulted_GetRef();Each.Settle=Settle;Each.Setup=MoveTemp(Do);};
            Restore(.35,[this](ALDPlayerController& PC){ClearField(PC,TEXT("restore"));PC.CancelArmedCombat();Dev(PC,ELDDevTestOp::ClearCards,0);});
            Restore(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetSkill,0,FName(TEXT("craft_e_directional")),2);});
            Restore(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::InstallCard,0,FName(TEXT("build_fan_shot")),0);});
            Restore(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::InstallCard,0,FName(TEXT("build_guard")),1);});
            Restore(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetPeaceful,1);});
            Restore(.35,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::RefillResources,0);});
            Restore(1.,[](ALDPlayerController& PC)
            {
                ELDGrowthReason Reason=ELDGrowthReason::None;
                PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,FVector(-6655.5,2419.2,1400.));
            });
        }
        // Every cell leaves the aim as it found it.
        if(!Plan.IsEmpty()){FShot& Last=Plan.AddDefaulted_GetRef();Last.Settle=.1;Last.Setup=[](ALDPlayerController& PC){PC.CancelArmedCombat();ShowCone(PC,false);if(PC.HUDUI){PC.HUDUI->DevAimMarks.Reset();}};}
    }

    // After the sequences: Q's landing in each element's colour (its element card installed, the real aim), then two reactions
    // with the aim up: fog on a unit's falling copy (the killing blow's reaction, as an observed death delivers it) and an
    // overload on a living unit.
    TWeakObjectPtr<ALDObservedEntityProxy> KillProxy;
    FVector KillAt=FVector::ZeroVector,OverAt=FVector::ZeroVector;
    FGuid OverHandle;uint32 OverEpoch=0;
    static FString EffectsNear(UWorld& World,const FVector& At,double Radius)
    {
        TArray<FString> Names;
        for(TObjectIterator<UNiagaraComponent> It;It;++It)
        {
            const UNiagaraComponent* Effect=*It;
            if(!IsValid(Effect)||Effect->GetWorld()!=&World||!Effect->IsActive()||!Effect->GetAsset()){continue;}
            if(FVector::Dist2D(Effect->GetComponentLocation(),At)<Radius){Names.AddUnique(Effect->GetAsset()->GetName());}
        }
        return FString::Join(Names,TEXT(","));
    }
    void PickReactionUnits(ALDPlayerController& PC)
    {
        int32 Width=0,Height=0;PC.GetViewportSize(Width,Height);
        const FVector From=Feet(PC);
        TArray<TPair<double,ALDObservedEntityProxy*>> Found;
        for(TActorIterator<ALDObservedEntityProxy> It(PC.GetWorld());It;++It)
        {
            ALDObservedEntityProxy* Proxy=*It;
            if(Proxy->IsHidden()||!Proxy->ObservedHandle.IsValid()){continue;}
            const double Dist=FVector::Dist2D(From,Proxy->GetActorLocation());
            FVector2D Screen;
            if(Dist<150.||Dist>1500.||!PC.ProjectWorldLocationToScreen(Proxy->GetActorLocation(),Screen,true)||Width<=0||Height<=0
                ||Screen.X<.15*Width||Screen.X>.85*Width||Screen.Y<.15*Height||Screen.Y>.85*Height){continue;}
            Found.Add({Dist,Proxy});
        }
        Found.Sort([](const auto& A,const auto& B){return A.Key<B.Key;});
        Facts->SetNumberField(TEXT("reaction_units"),Found.Num());
        if(Found.Num()>=1){KillProxy=Found[0].Value;KillAt=Found[0].Value->GetActorLocation();}
        if(Found.Num()>=2){OverHandle=Found[1].Value->ObservedHandle;OverEpoch=Found[1].Value->ObservedEpoch;OverAt=Found[1].Value->GetActorLocation();}
    }
    enum class EAimPlace:uint8{Open,Wall,Knock};
    struct FAimShape{const TCHAR* CellName;const TCHAR* Still;ELDCombatEntry Entry;uint8 Slot;const TCHAR* CardId;EAimPlace Place;};
    static TConstArrayView<FAimShape> AimShapes()
    {
        static const FAimShape List[]={
            {TEXT("aim_board"),TEXT("30_Aim_Board.png"),ELDCombatEntry::E,2,TEXT("build_escort"),EAimPlace::Open},
            {TEXT("aim_bounce"),TEXT("31_Aim_Bounce.png"),ELDCombatEntry::E,2,TEXT("build_bouncy"),EAimPlace::Wall},
            {TEXT("aim_knock"),TEXT("32_Aim_Knock.png"),ELDCombatEntry::E,2,TEXT("build_heavy"),EAimPlace::Knock},
            {TEXT("aim_trap"),TEXT("33_Aim_Trap.png"),ELDCombatEntry::Q,0,TEXT("build_mine"),EAimPlace::Open},
            // Not in the -Smoke set (CaptureAimPreview.ps1 $smokeCells): run it with -Only aim_stake.
            {TEXT("aim_stake"),TEXT("34_Aim_Stake.png"),ELDCombatEntry::Q,0,TEXT("build_gang"),EAimPlace::Open}};
        return List;
    }
    void BuildTailPlan()
    {
        Plan.Reset();
        FString Group;
        const auto Add=[this,&Group](const FString& Name,double Settle,int32 Decals,TFunction<void(ALDPlayerController&)> Setup)
        {
            FShot& Each=Plan.AddDefaulted_GetRef();Each.Name=Name;Each.Settle=Settle;Each.Decals=Decals;Each.Setup=MoveTemp(Setup);Each.Cell=Group;
        };
        struct FElementShot{const TCHAR* Name;const TCHAR* Card;};
        static const FElementShot Elements[]={{TEXT("fire"),TEXT("build_blaze")},{TEXT("shock"),TEXT("build_spark")},{TEXT("chill"),TEXT("build_frost")},
            {TEXT("rot"),TEXT("build_rot")},{TEXT("water"),TEXT("build_soak")}};
        bool bAny=Wanted(TEXT("icons"))||Wanted(TEXT("reaction_fog"))||Wanted(TEXT("reaction_overload"));
        for(const FAimShape& Shape:AimShapes()){bAny|=Wanted(Shape.CellName);}
        for(const FElementShot& Element:Elements){bAny|=Wanted(FString(TEXT("element_"))+Element.Name);}
        if(!bAny){return;}
        // The field's countdown held while these run (the sequences leave little of it), let go at the end.
        Add(FString(),.3,-1,[this](ALDPlayerController& PC){Check(Dev(PC,ELDDevTestOp::SetCountdownPaused,1),TEXT("The field countdown holds for the element and reaction shots"));});
        // The action bar's Q/W/E faces as the build shows them (no aim up).
        Group=TEXT("icons");
        if(Wanted(Group)){Add(TEXT("icons.png"),.4,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();});}
        for(const FElementShot& Element:Elements)
        {
            const FString Name=Element.Name;const FName Card(Element.Card);
            Group=FString(TEXT("element_"))+Name;
            if(!Wanted(Group)){continue;}
            Add(FString(),bStills?.35:.6,-1,[this,Name](ALDPlayerController& PC)
            {PC.CancelArmedCombat();Check(Dev(PC,ELDDevTestOp::ClearCards,0),Name+TEXT(": the cards leave the build"));});
            Add(FString(),bStills?.35:.6,-1,[this,Name,Card](ALDPlayerController& PC){Check(Dev(PC,ELDDevTestOp::InstallCard,0,Card,0),Name+TEXT(": its element card goes on Q"));});
            Add(FString::Printf(TEXT("20_Element_%s_Ground.png"),*Name),.7,1,[this,Name](ALDPlayerController& PC)
            {
                Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);
                const int32 Shown=PC.HUDUI?int32(PC.HUDUI->OwnEntryElement(ELDCombatEntry::Q)):-1;
                Facts->SetNumberField(TEXT("element_")+Name+TEXT("_q"),Shown);
                Check(Shown>0,Name+TEXT(": Q casts with the element"),FString::FromInt(Shown));
            });
        }
        Group.Reset();
        if(Wanted(TEXT("reaction_fog"))||Wanted(TEXT("reaction_overload")))
        {Add(FString(),.4,-1,[this](ALDPlayerController& PC){PC.CancelArmedCombat();PickReactionUnits(PC);});}
        Group=TEXT("reaction_fog");
        if(Wanted(Group))
        {
            Add(TEXT("21_Reaction_Fog_OnKill.png"),.5,1,[this](ALDPlayerController& PC)
            {
                ALDObservedEntityProxy* Proxy=KillProxy.Get();
                if(!Proxy){SkipCell(TEXT("no unit stands in view to fall"));return;}
                Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);
                FLDObservedClear Clear;Clear.Handle=Proxy->ObservedHandle;Clear.ObservationEpoch=Proxy->ObservedEpoch;Clear.Reason=ELDObservedClearReason::ObservedDeath;
                Clear.Reaction=uint8(ELDCombatReaction::Fog);Clear.ReactionElement=uint8(ELDCombatElement::Water);
                Proxy->PlayDeathFall(Clear);Proxy->SetActorHiddenInGame(true);
            });
            Add(FString(),.05,-1,[this](ALDPlayerController& PC)
            {
                const FString Fog=EffectsNear(*PC.GetWorld(),KillAt,500.);
                Facts->SetStringField(TEXT("fog_effects"),Fog);
                Check(Fog.Contains(TEXT("Exp_01"))&&Fog.Contains(TEXT("NS_EMP_Vortex")),TEXT("The falling copy shows the fog's two layers"),Fog);
                bool bLive=false;
                Check(DecalsShown(*PC.GetWorld(),bLive,true)>0&&bLive,TEXT("The aim stays up while the fog plays"));
                if(ALDObservedEntityProxy* Proxy=KillProxy.Get()){Proxy->SetActorHiddenInGame(false);}
                PC.CancelArmedCombat();
            });
        }
        Group=TEXT("reaction_overload");
        if(Wanted(Group))
        {
            Add(TEXT("22_Reaction_Overload.png"),.4,1,[this](ALDPlayerController& PC)
            {
                const ALDWorldViewRelay* Relay=PC.LocalView();
                auto* Body=Relay&&OverHandle.IsValid()?const_cast<ULDHumanoidVisualComponent*>(Relay->ReadPresentedBody(OverHandle,OverEpoch)):nullptr;
                if(!Body){SkipCell(TEXT("no second unit stands in view"));return;}
                Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);
                Body->SetReaction(uint8(ELDCombatReaction::Overload),uint8(ELDCombatElement::Shock),0.f,FPlatformTime::Seconds());
            });
            Add(FString(),.05,-1,[this](ALDPlayerController& PC)
            {
                const FString Overload=EffectsNear(*PC.GetWorld(),OverAt,500.);
                Facts->SetStringField(TEXT("overload_effects"),Overload);
                Check(Overload.Contains(TEXT("N_ExplosionAir")),TEXT("The living unit shows the overload"),Overload);
                // The burst's particles are random per run: the smoke compare leaves its screen box out
                // (Scripts/AimSmokeCompare.py, <stem>.mask.json) and relies on the check above for its presence.
                int32 Width=0,Height=0;PC.GetViewportSize(Width,Height);
                FBox2D Box(ForceInit);
                for(int32 Side=0;Side<16&&Width>0&&Height>0;++Side)
                {
                    const double Turn=2.*UE_DOUBLE_PI*(Side%8)/8.;
                    FVector2D Screen;
                    if(PC.ProjectWorldLocationToScreen(OverAt+FVector(FMath::Cos(Turn)*450.,FMath::Sin(Turn)*450.,Side<8?0.:220.),Screen))
                    {Box+=FVector2D(Screen.X/Width,Screen.Y/Height);}
                }
                if(Box.bIsValid)
                {
                    Box=Box.ExpandBy(.02);
                    FFileHelper::SaveStringToFile(FString::Printf(TEXT("{\"box\": [%.4f, %.4f, %.4f, %.4f]}\n"),
                        FMath::Max(0.,Box.Min.X),FMath::Max(0.,Box.Min.Y),FMath::Min(1.,Box.Max.X),FMath::Min(1.,Box.Max.Y)),
                        *FPaths::Combine(Output,TEXT("22_Reaction_Overload.mask.json")));
                }
                PC.CancelArmedCombat();
            });
        }
        // The creation aim shapes, a still each with the aim up (part of CaptureAimPreview.ps1 -Smoke): the
        // board's face line and normal tick (E with 反弹板), the bouncing flight's reflected path off the map's geometry (E with
        // 弹弹乐), a push's end point and wall-hit marker on a camp member before a wall (E with 重击), the trap's ring and
        // launch arrow (Q with 弹簧陷阱); outside the smoke set, the stake's post on the landing and its line back to the caster,
        // its one end on a clean field (Q with 拉帮结派). They run after every
        // other smoke cell, so their casts, cards and spots never reach an accepted still before them; each starts from the
        // sunlit street spot on a clean field.
        for(const FAimShape& Shape:AimShapes())
        {
            Group=Shape.CellName;
            if(!Wanted(Group)){continue;}
            const FAimShape Each=Shape;
            Add(FString(),.35,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();Dev(PC,ELDDevTestOp::ClearCards,0);});
            Add(FString(),.35,-1,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::RefillResources,0);});
            Add(FString(),.35,-1,[](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::SetSkill,0,FName(TEXT("craft_e_directional")),2);});
            if(Each.CardId){Add(FString(),.35,-1,[Each](ALDPlayerController& PC){Dev(PC,ELDDevTestOp::InstallCard,0,FName(Each.CardId),Each.Slot);});}
            Add(FString(),1.,-1,[](ALDPlayerController& PC)
            {
                ELDGrowthReason Reason=ELDGrowthReason::None;
                PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,FVector(-6655.5,2419.2,1400.));
            });
            Add(FString(),1.,-1,[this,Each](ALDPlayerController& PC)
            {
                bool bFound=false;
                if(Each.Place==EAimPlace::Knock)
                {
                    bFound=FindMemberRun(PC,120.,320.,true);
                    if(bFound){GoTo(PC,MechPoint-MechDir*380.);}
                }
                else
                {
                    bFound=Each.Place==EAimPlace::Wall?FindBounceSpot(PC,250.,550.):FindSpot(PC,0.,900.,false,true);
                    if(bFound){GoTo(PC,MechPoint);}
                }
                if(!bFound)
                {
                    SkipCell(Each.Place==EAimPlace::Wall?TEXT("no bounce spot near the street: ")+BounceMiss
                        :FString(TEXT("no spot for the aim shape near the street")));
                }
            });
            Add(Each.Still,.7,1,[this,Each](ALDPlayerController& PC)
            {
                const ALDCharacter* Member=MechOther.Get();
                const FVector Target=Each.Place==EAimPlace::Knock&&Member?FootOf(*Member)
                    :Feet(PC)+MechDir*(Each.Place==EAimPlace::Wall?800.:400.);
                Aim(PC,Target);PC.ActivateCombatEntry(Each.Entry);
            });
            Add(FString(),.1,-1,[](ALDPlayerController& PC){PC.CancelArmedCombat();});
        }
        Group.Reset();
        Add(FString(),.2,-1,[this](ALDPlayerController& PC){Check(Dev(PC,ELDDevTestOp::SetCountdownPaused,0),TEXT("The field countdown runs again"));});
    }

    // The four deliveries' sequences (docs/systems/VISION_AND_UI.md, aim preview): Delivery_View/00000.png on, the aim held for
    // SeqConfirm frames, then confirmed and recorded for SeqAfter more (the windup and the release's 0.8 s). Swap: the E slot's
    // skill set before it (the targeted one shares E with the directional one, which is set back for the dark pass). The list runs twice: on the sunlit paving and
    // then, the caster moved into shade found by tracing toward the sun (Delivery_View_dark), on a dark surface. The _real
    // enemy views (sunlit pass only) keep the game's own windup length instead of the prototype's slowed timeline.
    struct FSequence{const TCHAR* Name;ELDCombatEntry Entry;bool bThreat;const TCHAR* Swap;bool bReal=false;};
    static constexpr int32 SeqConfirm=36,SeqAfter=100;
    // The enemy views replay on the prototype's timeline (targeting-v2/b.html: a 2.3 s windup, then the 0.8 s release): the
    // hand-laid lock on the target, and the real threat marks of the other deliveries snapshotted where they first appear
    // and laid again (ULDHUD::bDevAimMarksOnly) charging over SeqLockFrames. The game's own windups are shorter.
    static constexpr int32 SeqLockFrames=69;
    // The targeted skill's real windup (craft_e_targeted, 0.15 s) for the hand-laid lock of targeted_enemy_real.
    static constexpr int32 SeqRealLockFrames=5;
    TArray<LDAimDecal::FMark> SeqSnap;
    FVector ShadeSpot=FVector::ZeroVector;
    bool bSeqSwapped=false;
    int32 SeqTries=0;
    int32 SeqSnapFrame=-1;
    int32 Seq=0,SeqFrame=-1;
    FVector SeqTarget=FVector::ZeroVector;
    bool bSeqTarget=false;
    static TConstArrayView<FSequence> Sequences()
    {
        static const FSequence List[]={
            {TEXT("ground_own"),ELDCombatEntry::Q,false,nullptr},{TEXT("directional_own"),ELDCombatEntry::E,false,TEXT("craft_e_directional")},
            {TEXT("ground_enemy"),ELDCombatEntry::Q,true,nullptr},{TEXT("directional_enemy"),ELDCombatEntry::E,true,TEXT("craft_e_directional")},
            {TEXT("targeted_own"),ELDCombatEntry::E,false,TEXT("craft_e_targeted")},{TEXT("targeted_enemy"),ELDCombatEntry::E,true,TEXT("craft_e_targeted")},
            // W last: its card (护身) shields the caster for 3 s, whose look would sit at the feet in every later sequence.
            {TEXT("self_own"),ELDCombatEntry::W,false,nullptr},{TEXT("self_enemy"),ELDCombatEntry::W,true,nullptr},
            {TEXT("ground_enemy_real"),ELDCombatEntry::Q,true,nullptr,true},{TEXT("directional_enemy_real"),ELDCombatEntry::E,true,TEXT("craft_e_directional"),true},
            {TEXT("targeted_enemy_real"),ELDCombatEntry::E,true,TEXT("craft_e_targeted"),true},{TEXT("self_enemy_real"),ELDCombatEntry::W,true,nullptr,true},
            // The own self skill as a player presses it (the key's press path, its area held through the cast, not replayed).
            {TEXT("self_own_real"),ELDCombatEntry::W,false,nullptr,true}};
        return List;
    }
    // The other unit the local view shows nearest the frame's middle-right (the targeted skill's lock), within 1200 cm and
    // well inside the frame (its feet between 15 % and 85 % of the view each way).
    bool NearestUnit(ALDPlayerController& PC,FVector& Out,double Within=1200.,bool bInFrame=true) const
    {
        int32 Width=0,Height=0;
        PC.GetViewportSize(Width,Height);
        const ALDWorldViewRelay* Relay=PC.LocalView();
        const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
        if(!Read.Frame){return false;}
        const FVector From=Feet(PC);
        double Best=Within*Within;bool bFound=false;
        for(const FLDObservedUnitView& Unit:Read.Frame->Units)
        {
            const double Dist=FVector::DistSquared2D(From,FVector(Unit.FeetCm));
            if(Dist<100.*100.||Dist>=Best){continue;}
            FVector2D Screen;
            if(bInFrame&&(!PC.ProjectWorldLocationToScreen(FVector(Unit.FeetCm)+FVector(0,0,90.),Screen,true)||Width<=0||Height<=0
                ||Screen.X<.15*Width||Screen.X>.85*Width||Screen.Y<.15*Height||Screen.Y>.85*Height)){continue;}
            Best=Dist;Out=FVector(Unit.FeetCm);bFound=true;
        }
        return bFound;
    }
    // A standing spot in shade: on the caster's floor within 2000 cm, where the caster's feet and the ground the sequences aim
    // at (up to 500 cm right and 300 cm up the screen) all see no sun (a trace toward the directional light hits). Falls back
    // to 330 cm left and 350 cm up the screen.
    FVector FindShade(ALDPlayerController& PC,UWorld& World) const
    {
        const FVector Base=Feet(PC);
        const FVector Fallback=Base-ScreenRight(PC)*330.+ScreenUp(PC)*350.;
        // The sun: the brightest shadow-casting directional light.
        FVector Sun=FVector::ZeroVector;float Brightest=-1.f;
        for(TActorIterator<ADirectionalLight> It(&World);It;++It)
        {
            const ULightComponent* Light=It->GetLightComponent();
            if(!Light||!Light->IsVisible()||!Light->CastShadows||Light->Intensity<=Brightest){continue;}
            Brightest=Light->Intensity;Sun=-Light->GetDirection();
        }
        if(Sun.IsNearlyZero()){return Fallback;}
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDAimShade),true);
        if(const APawn* Body=PC.GetPawn()){Query.AddIgnoredActor(Body);}
        const auto Floor=[&](const FVector& At,FVector& Out)
        {
            FHitResult Hit;
            if(!World.LineTraceSingleByChannel(Hit,At+FVector(0,0,400.),At-FVector(0,0,400.),ECC_Visibility,Query)){return false;}
            Out=Hit.ImpactPoint;return FMath::Abs(Out.Z-Base.Z)<60.;
        };
        // Shade: the way to the sun blocked by something that casts a shadow in game (volumes and hidden roofs skipped).
        const auto Shaded=[&](const FVector& Ground)
        {
            FCollisionQueryParams Ray=Query;
            for(int32 Try=0;Try<6;++Try)
            {
                FHitResult Hit;
                if(!World.LineTraceSingleByChannel(Hit,Ground+FVector(0,0,25.),Ground+FVector(0,0,25.)+Sun*8000.,ECC_Visibility,Ray)){return false;}
                const UPrimitiveComponent* Part=Hit.GetComponent();
                if(Part&&Part->CastShadow&&(Part->ShouldRender()||Part->bCastHiddenShadow)){return true;}
                Ray.AddIgnoredComponent(Part);
            }
            return false;
        };
        double Best=TNumericLimits<double>::Max();FVector Found=Fallback;
        for(int32 X=-10;X<=10;++X)for(int32 Y=-10;Y<=10;++Y)
        {
            const FVector Spot=Base+FVector(X*200.,Y*200.,0.);
            const double Dist=FVector::DistSquared2D(Spot,Base);
            if(Dist>=Best){continue;}
            bool bAll=true;
            for(int32 R=0;R<=2&&bAll;++R)for(int32 U=-1;U<=2&&bAll;++U)
            {
                FVector Ground;
                bAll=Floor(Spot+ScreenRight(PC)*(250.*R)+ScreenUp(PC)*(150.*U),Ground)&&Shaded(Ground);
            }
            if(bAll){Best=Dist;Found=Spot;}
        }
        return Found;
    }
    void SequenceFacts(UWorld& World,const FString& Name,int32 Frame)
    {
        bool bLive=false;
        const int32 Decals=DecalsShown(World,bLive);
        int32 Curtains=0;
        for(TActorIterator<ALDAimDecalsActor> It(&World);It;++It){Curtains+=It->ShownCurtainCount();}
        Facts->SetStringField(FString::Printf(TEXT("%s_f%02d"),*Name,Frame),FString::Printf(TEXT("live=%d decals=%d threats=%d releases=%d curtains=%d"),
            bLive?1:0,Decals,ThreatsShown(World),ReleasesShown(World),Curtains));
    }
    // The fast check's key frames (the gallery's moments: the aim, 35 % and 90 % into the warning, the release); the smoke
    // check keeps one, the aim (a self skill's held area for a self cell, 35 % into the warning for an enemy view).
    bool IsKeyFrame(const FString& Name,int32 Frame) const
    {
        if(bSmoke){return Frame==(Name.StartsWith(TEXT("self"))||Name.Contains(TEXT("_enemy"))?62:30);}
        return Frame==30||Frame==62||Frame==100||Frame==112;
    }
    int32 LastFrame(const FString& Name) const
    {
        if(!bStills){return SeqConfirm+SeqAfter;}
        return bSmoke?(Name.StartsWith(TEXT("self"))||Name.Contains(TEXT("_enemy"))?63:31):113;
    }
    bool RunSequences(ALDPlayerController& PC,UWorld& World,double Now)
    {
        const TConstArrayView<FSequence> List=Sequences();
        if(Seq>=2*List.Num()){return false;}
        const bool bDark=Seq>=List.Num();
        const FSequence& Each=List[Seq%List.Num()];
        if(bDark&&Each.bReal){++Seq;return true;}
        const FString Name=FString(Each.Name)+(bDark?TEXT("_dark"):TEXT(""));
        if(SeqFrame<0&&Step==0&&!bSeqSwapped)
        {
            if(!Wanted(Name)){++Seq;return true;}
            // A clean field (nothing stands before a sequence's first cast, so its look is unchanged).
            ClearField(PC,Name);
            BeginCell(Name);
        }
        if(SeqFrame<0)
        {
            // Between sequences (real time): the skill swapped in, the casts settled, then the fixed step on.
            FApp::SetUseFixedTimeStep(false);
            if(Step==0)
            {
                if(!bSeqSwapped)
                {
                    PC.CancelArmedCombat();
                    LDWorldLabels::bDevOwnAsThreat=Each.bThreat;
                    if(PC.HUDUI){PC.HUDUI->DevAimMarks.Reset();}
                    if(Each.Swap&&!Dev(PC,ELDDevTestOp::SetSkill,0,FName(Each.Swap),2)){return true;}
                    bSeqSwapped=true;SeqTries=0;
                    // The teleport on a later tick: a dev request in the swap's frame was refused (round 1's dark captures).
                    if(bDark){At=Now;return true;}
                }
                // The dark pass stands in shade (found once, where the pass starts); every sequence of it starts there again (a
                // dash or a lock moves the caster). A refused teleport is retried for up to 2 s.
                if(bDark)
                {
                    if(ShadeSpot.IsZero()){ShadeSpot=FindShade(PC,World);Facts->SetStringField(TEXT("dark_spot"),ShadeSpot.ToString());}
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    const bool bMoved=PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,ShadeSpot+FVector(0,0,300.))!=0;
                    if(!bMoved&&Now-At<2.){return true;}
                    Facts->SetBoolField(Name+TEXT("_teleported"),bMoved);
                }
                bSeqSwapped=false;
                Step=1;At=Now;return true;
            }
            // The targeted skill's lock in range and inside the frame: the caster stands left of a unit, about half its range off.
            if(Step==1&&!bDark&&FString(Each.Name)==TEXT("targeted_own"))
            {
                if(Now-At<1.){return true;}
                FVector Unit;
                const FLDCombatEntryView* Entry=PC.CombatView.Entries.FindByPredicate([](const FLDCombatEntryView& View){return View.Entry==ELDCombatEntry::E;});
                const double Range=Entry&&Entry->RangeCm>0?double(Entry->RangeCm):500.;
                if(NearestUnit(PC,Unit,3000.,false))
                {
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    const FVector Stand=Unit-ScreenRight(PC)*FMath::Min(Range*.55,450.)+FVector(0,0,300.);
                    Facts->SetStringField(TEXT("targeted_range_cm"),FString::Printf(TEXT("%.0f"),Range));
                    Facts->SetBoolField(TEXT("targeted_teleported"),PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,Stand)!=0);
                }
                Step=2;At=Now;return true;
            }
            // After a W press (a self sequence, the showcase) its 3 s shield lapses before the next sequence.
            if(Now-At<(bStills?1.:1.5)||FPlatformTime::Seconds()-LastShieldAt<3.6){return true;}
            bSeqTarget=Each.Entry==ELDCombatEntry::E&&FString(Each.Name).StartsWith(TEXT("targeted"))&&NearestUnit(PC,SeqTarget);
            if(FString(Each.Name).StartsWith(TEXT("targeted"))&&!bSeqTarget)
            {
                SkipCell(TEXT("no unit to lock stands near"));EndCell();
                ++Seq;Step=0;At=Now;return true;
            }
            Step=0;SeqFrame=0;
            FApp::SetUseFixedTimeStep(true);FApp::SetFixedDeltaTime(1./30.);
            return true;
        }
        if(FScreenshotRequest::IsScreenshotRequested()){return true;}
        if(SeqFrame>=LastFrame(Name))
        {
            EndCell();
            if(PC.Navigation){PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
            if(PC.HUDUI){PC.HUDUI->bDevAimMarksOnly=false;PC.HUDUI->DevAimMarks.Reset();}
            SeqSnap.Reset();SeqSnapFrame=-1;
            ++Seq;SeqFrame=-1;Step=0;At=Now;return true;
        }
        const FVector Base=Feet(PC);
        FVector AimAt=Base+ScreenRight(PC)*450.;
        if(Name.StartsWith(TEXT("directional"))){AimAt=Base+ScreenRight(PC)*500.+ScreenUp(PC)*300.;}
        else if(Name.StartsWith(TEXT("self"))){AimAt=Base+ScreenUp(PC)*300.;}
        else if(Name.StartsWith(TEXT("targeted"))&&bSeqTarget){AimAt=SeqTarget;}
        // A self skill fires on its press (no aim to hold): pressed on the confirm frame.
        const bool bSelf=Name.StartsWith(TEXT("self"));
        if(SeqFrame==0&&!bSelf){Aim(PC,AimAt);PC.ActivateCombatEntry(Each.Entry);}
        if(SeqFrame<SeqConfirm){Aim(PC,AimAt);}
        // A unit skill locks what is under the pointer (ResolveQuickCastUnit reads the screen pointer, not the dev aim ray):
        // the dev pointer stands on the target's body.
        if(bSeqTarget&&PC.Navigation)
        {
            FVector2D Screen;
            if(PC.ProjectWorldLocationToScreen(SeqTarget+FVector(0,0,90.),Screen,true)){PC.Navigation->DevSetPointer(Screen);}
        }
        if(SeqFrame==SeqConfirm)
        {
            if(bSelf&&Each.bReal&&!Each.bThreat){PC.PressSkill(Each.Entry);LastShieldAt=FPlatformTime::Seconds();}
            else if(bSelf){PC.ActivateCombatEntry(Each.Entry);LastShieldAt=FPlatformTime::Seconds();}
            else{PC.ConfirmArmedCombat();}
        }
        // The lock as its target sees it (the local relay reports a lock only on the local body): laid by hand at the unit's
        // feet through the same mark, charging over SeqLockFrames and then releasing.
        if(Each.bThreat&&bSeqTarget&&PC.HUDUI)
        {
            PC.HUDUI->DevAimMarks.Reset();
            const int32 LockFrames=Each.bReal?SeqRealLockFrames:SeqLockFrames;
            if(SeqFrame>=SeqConfirm&&SeqFrame<SeqConfirm+LockFrames+(Each.bReal?0:2))
            {
                LDAimDecal::FMark Lock;Lock.Kind=LDAimDecal::EKind::Lock;Lock.At=SeqTarget+FVector(0,0,3);Lock.RadiusCm=66.f;
                Lock.RunSeconds=float(LockFrames)/30.f;
                Lock.Ink=LDAimDecal::ThreatInk(.95f);Lock.bThreat=true;Lock.Progress=FMath::Clamp(float(SeqFrame-SeqConfirm)/float(LockFrames),0.f,1.f);
                PC.HUDUI->DevAimMarks.Add(Lock);
            }
        }
        // The other enemy views: the real threat marks (and the feet ring) snapshotted on their first frame, then replayed. The
        // own self area too: a self skill fires on its press and shows its area for a few frames only, so it is held as the
        // prototype holds it.
        // The _real enemy views replay their snapshot too, each mark over its own real run (FMark::RunSeconds: the windup, a
        // landing's warning) at the sequence's 30 fps: the live relay's playback clock runs on the wall clock, which the fixed
        // step leaves far behind (a still per frame), so its live warnings would race and flicker in these captures.
        const bool bReplay=Each.bReal?Each.bThreat:(Each.bThreat||bSelf);
        if(bReplay&&!bSeqTarget&&PC.HUDUI&&SeqFrame>=SeqConfirm)
        {
            if(SeqSnapFrame<0)
            {
                TArray<LDAimDecal::FMark> Current;
                PC.HUDUI->CollectAimMarks(Current);
                const auto Shown=[bThreat=Each.bThreat](const LDAimDecal::FMark& Mark){return bThreat?Mark.bThreat:(!Mark.bThreat&&Mark.Kind==LDAimDecal::EKind::Area);};
                if(Current.ContainsByPredicate(Shown))
                {
                    SeqSnap=Current.FilterByPredicate([&Shown](const LDAimDecal::FMark& Mark){return Shown(Mark)||Mark.Kind==LDAimDecal::EKind::Foot;});
                    SeqSnapFrame=SeqFrame;
                    PC.HUDUI->bDevAimMarksOnly=true;
                    Facts->SetNumberField(Name+TEXT("_snap_frame"),SeqSnapFrame);
                    Facts->SetNumberField(Name+TEXT("_snap_marks"),SeqSnap.Num());
                }
            }
            if(SeqSnapFrame>=0)
            {
                const int32 Run=SeqFrame-SeqSnapFrame;
                PC.HUDUI->DevAimMarks.Reset();
                for(const LDAimDecal::FMark& Mark:SeqSnap)
                {
                    // Real: shown on frames 0..N-1 of its N-frame run (charging Run/N, drawn a frame ahead), gone on frame N
                    // as at its impact. The prototype's timeline: SeqLockFrames, then gone.
                    const int32 Frames=Each.bReal?FMath::Max(2,FMath::RoundToInt32((Mark.RunSeconds>0.f?Mark.RunSeconds:.2f)*30.f)):SeqLockFrames;
                    if(Mark.Kind!=LDAimDecal::EKind::Foot&&(Each.bReal?Run>=Frames:Run>Frames)){continue;}
                    LDAimDecal::FMark& Laid=PC.HUDUI->DevAimMarks.Add_GetRef(Mark);
                    if(Mark.bThreat){Laid.Progress=FMath::Clamp(float(Run)/float(Frames),0.f,1.f);Laid.RunSeconds=float(Frames)/30.f;}
                    else if(Mark.Kind!=LDAimDecal::EKind::Foot){Laid.Pulse=0.f;}
                    if(Run==0&&Mark.bThreat){Facts->SetNumberField(Name+TEXT("_run_frames"),Frames);}
                }
            }
        }
        if(SeqFrame==SeqConfirm-2||SeqFrame==SeqConfirm+3||SeqFrame==SeqConfirm+12||SeqFrame==SeqConfirm+24||SeqFrame==SeqConfirm+40){SequenceFacts(World,Name,SeqFrame);}
        HideRestricted(World);
        if(!bStills){Shoot(FPaths::Combine(Output,Name,FString::Printf(TEXT("%05d"),SeqFrame)));}
        else if(IsKeyFrame(Name,SeqFrame))
        {
            const FString Still=FString::Printf(TEXT("%s_f%03d"),*Name,SeqFrame);
            Shoot(FPaths::Combine(Output,Still),FIntRect(),true);Shots.Add(MakeShared<FJsonValueString>(Still+TEXT(".jpg")));
        }
        ++SeqFrame;
        return true;
    }

    // The indicator's frame cost (CaptureAimPreview.ps1 -Perf; Artifacts/ux-candidates/aim-vfx-redesign/perf/README.md): the
    // fixed camera on the sunlit street, uncapped, no vsync; each scenario's marks laid through the HUD's dev marks alone (the
    // real Q and E aims snapshotted first), warmed up, then PerfFrames frames sampled: the frame, the GPU frame, the game,
    // render and RHI threads, and the carrier's tick (mark collection and Present with its upload). One ProfileGPU per
    // scenario follows, framed in the log by LD_AIM_PERF_PROFILE markers (the pass's own GPU time).
    bool bPerf=false;
    int32 PerfFrames=400;
    // -LDAimCaptureRef=<package>: after all the numbers, each scenario again, paused, shot three times without UI: the pass
    // with M_LDAimTarget (AB/<scenario>_new.png), with this reference copy (_ref.png, ld.Aim.Material) and with M_LDAimTarget
    // again (_new2.png, the floor): a shader change compared without run-to-run noise.
    FString PerfRef;
    bool bPerfAB=false;
    struct FPerfScene{FString Name;TArray<LDAimDecal::FMark> Marks;bool bLive=false;};
    TArray<FPerfScene> PerfScenes;
    TArray<LDAimDecal::FMark> PerfQ,PerfE;
    struct FPerfSample{double Frame,Gpu,Game,Render,Rhi,Tick,Present;};
    TArray<FPerfSample> PerfSamples;
    TArray<TSharedPtr<FJsonValue>> PerfRows;
    int32 PerfScene=0,PerfStep=0,PerfShown=0;
    static double Percentile(TArray<double> Values,double P)
    {
        if(Values.IsEmpty()){return 0.;}
        Values.Sort();
        return Values[FMath::Clamp(int32(FMath::CeilToDouble(P*Values.Num()))-1,0,Values.Num()-1)];
    }
    static LDAimDecal::FMark PerfMark(LDAimDecal::EKind Shape,const FVector& Where,float Radius,bool bThreat,float Progress=-1.f)
    {
        LDAimDecal::FMark Mark;Mark.Kind=Shape;Mark.At=Where;Mark.RadiusCm=Radius;Mark.bThreat=bThreat;Mark.Progress=Progress;
        Mark.Ink=bThreat?LDAimDecal::ThreatInk(.95f):FLinearColor(LDInk::AimPlain.R,LDInk::AimPlain.G,LDInk::AimPlain.B,.95f);
        Mark.Element=bThreat?-1:0;
        return Mark;
    }
    void BuildPerfScenes(ALDPlayerController& PC)
    {
        using namespace LDAimDecal;
        const FVector Base=Feet(PC)+FVector(0,0,3);
        const FVector R=ScreenRight(PC),U=ScreenUp(PC);
        const auto Main=[](const FMark& Mark){return Mark.Kind==EKind::Area&&Mark.Strength>=.9f&&!Mark.bThreat;};
        FPerfScene* Scene=nullptr;
        const auto Add=[this,&Scene](const TCHAR* Name){Scene=&PerfScenes.AddDefaulted_GetRef();Scene->Name=Name;};
        Add(TEXT("off"));
        // One own ground landing with everything it stands: the curtain and motes, the thrown arc's beads, the beam and orb,
        // its tether (the real Q aim's main landing, or one laid by hand).
        Add(TEXT("ground_own_1"));
        for(const FMark& Mark:PerfQ){if(Main(Mark)){Scene->Marks.Add(Mark);break;}}
        if(Scene->Marks.IsEmpty())
        {
            FMark Land=PerfMark(EKind::Area,Base+R*450.,160.f,false);Land.bArc=true;Land.From=Base+FVector(0,0,ArcFromCm);Scene->Marks.Add(Land);
        }
        Add(TEXT("corridor_own"));
        for(const FMark& Mark:PerfE){if(Mark.Kind==EKind::Corridor){Scene->Marks.Add(Mark);}}
        if(Scene->Marks.IsEmpty())
        {
            FMark Line=PerfMark(EKind::Corridor,Base,60.f,false);Line.Along=(R*500.+U*300.).GetSafeNormal();Line.LengthCm=700.f;Scene->Marks.Add(Line);
        }
        Add(TEXT("targeted_own"));
        {
            FMark Lock=PerfMark(EKind::Lock,Base+R*450.,58.f,false);Lock.bArc=true;Lock.From=Base;Scene->Marks.Add(Lock);
        }
        Add(TEXT("self_own"));
        Scene->Marks.Add(PerfMark(EKind::Area,Base,250.f,false));
        // The real Q aim as the HUD lays it: 天女散花's three landings, the range ring, the feet ring.
        Add(TEXT("fan_3_real"));
        Scene->Marks=PerfQ;
        // The worst realistic frame: the own fan up while nine other players' warnings charge over the screen (cracks).
        Add(TEXT("worst_3own_9threat"));
        Scene->Marks=PerfQ;
        for(int32 Index=0;Index<9;++Index)
        {
            const FVector Spot=Base+R*(-750.+375.*double(Index%5))+U*(Index<5?-330.:300.);
            const int32 Kind=Index%3;
            FMark Threat=PerfMark(Kind==0?EKind::Area:(Kind==1?EKind::Corridor:EKind::Cone),Spot,Kind==0?190.f:(Kind==1?70.f:380.f),true,.6f);
            Threat.Along=Kind==1?R:-U;Threat.LengthCm=600.f;Threat.HalfAngleDeg=30.f;
            Scene->Marks.Add(Threat);
        }
        // The table's cap: 32 rows (own and threat areas in a grid over the screen, threats charging).
        Add(TEXT("cap_32"));
        for(int32 Index=0;Index<36;++Index)
        {
            const FVector Spot=Base+R*(-860.+245.*double(Index%8))+U*(-420.+280.*double((Index/8)%4))+R*(Index>=32?120.:0.);
            const bool bThreat=Index%2==1;
            Scene->Marks.Add(PerfMark(EKind::Area,Spot,100.f,bThreat,bThreat?.6f:-1.f));
        }
        // The real Q aim held live (the HUD's own mark collection on the game thread).
        Add(TEXT("fan_3_live"));
        Scene->bLive=true;
        Add(TEXT("off_end"));
    }
    void ClosePerfScene(const FPerfScene& Scene)
    {
        auto Row=MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("scenario"),Scene.Name);
        Row->SetNumberField(TEXT("frames"),PerfSamples.Num());
        Row->SetNumberField(TEXT("marks_in"),Scene.Marks.Num());
        Row->SetNumberField(TEXT("shown"),PerfShown);
        const auto Stat=[this,&Row](const TCHAR* Name,double FPerfSample::*Field)
        {
            TArray<double> Values;double Sum=0.;
            for(const FPerfSample& Each:PerfSamples){Values.Add(Each.*Field);Sum+=Each.*Field;}
            Row->SetNumberField(FString(Name)+TEXT("_mean"),PerfSamples.IsEmpty()?0.:Sum/PerfSamples.Num());
            Row->SetNumberField(FString(Name)+TEXT("_p50"),Percentile(Values,.5));
            Row->SetNumberField(FString(Name)+TEXT("_p95"),Percentile(Values,.95));
            Row->SetNumberField(FString(Name)+TEXT("_p99"),Percentile(Values,.99));
        };
        Stat(TEXT("frame_ms"),&FPerfSample::Frame);Stat(TEXT("gpu_ms"),&FPerfSample::Gpu);Stat(TEXT("game_ms"),&FPerfSample::Game);
        Stat(TEXT("render_ms"),&FPerfSample::Render);Stat(TEXT("rhi_ms"),&FPerfSample::Rhi);Stat(TEXT("carrier_tick_ms"),&FPerfSample::Tick);
        Stat(TEXT("present_ms"),&FPerfSample::Present);
        UE_LOG(LogTemp,Display,TEXT("LD_AIM_PERF %s frames=%d shown=%d frame=%.3f gpu=%.3f game=%.3f tick=%.4f"),*Scene.Name,PerfSamples.Num(),PerfShown,
            Row->GetNumberField(TEXT("frame_ms_mean")),Row->GetNumberField(TEXT("gpu_ms_mean")),Row->GetNumberField(TEXT("game_ms_mean")),Row->GetNumberField(TEXT("carrier_tick_ms_mean")));
        PerfRows.Add(MakeShared<FJsonValueObject>(Row));
    }
    bool RunPerf(ALDPlayerController& PC,UWorld& World,double Now)
    {
        ALDAimDecalsActor* Carrier=nullptr;
        for(TActorIterator<ALDAimDecalsActor> It(&World);It;++It){Carrier=*It;break;}
        if(!PC.HUDUI||!Carrier){Check(false,TEXT("The perf stage finds the HUD and the aim carrier"));return false;}
        // Snapshots of the real aims (Q's fan, E's corridor), then the scenarios.
        if(PerfStep==0)
        {
            for(const TCHAR* Command:{TEXT("r.VSync 0"),TEXT("t.MaxFPS 0"),TEXT("r.ProfileGPU.ShowUI 0")}){GEngine->Exec(&World,Command);}
            PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);At=Now;PerfStep=1;return true;
        }
        if(PerfStep==1)
        {
            if(Now-At<.8){return true;}
            PC.HUDUI->CollectAimMarks(PerfQ);PC.CancelArmedCombat();
            Aim(PC,Feet(PC)+ScreenRight(PC)*500.+ScreenUp(PC)*300.);PC.ActivateCombatEntry(ELDCombatEntry::E);At=Now;PerfStep=2;return true;
        }
        if(PerfStep==2)
        {
            if(Now-At<.8){return true;}
            PC.HUDUI->CollectAimMarks(PerfE);PC.CancelArmedCombat();
            Facts->SetNumberField(TEXT("perf_q_marks"),PerfQ.Num());Facts->SetNumberField(TEXT("perf_e_marks"),PerfE.Num());
            BuildPerfScenes(PC);PerfScene=0;PerfStep=3;At=-1.;return true;
        }
        if(PerfScene>=PerfScenes.Num())
        {
            if(!PerfRef.IsEmpty()&&!bPerfAB)
            {
                // The A/B pass after every number: the renderer's frame-to-frame sources off (temporal AA, Lumen, eye
                // adaptation, clouds, light functions, virtual shadow caching, screen-space AO and reflections, the camera's post-process) so a paused
                // frame repeats and only the pass can differ (what still moves is measured by the new2 shot).
                bPerfAB=true;PerfScene=0;PerfStep=3;
                for(const TCHAR* Command:{TEXT("r.AntiAliasingMethod 0"),TEXT("r.DynamicGlobalIlluminationMethod 0"),TEXT("r.ReflectionMethod 0"),
                    TEXT("r.EyeAdaptationQuality 0"),TEXT("r.VolumetricFog 0"),TEXT("r.VolumetricCloud 0"),TEXT("r.LightFunctionQuality 0"),
                    TEXT("r.Shadow.Virtual.Enable 0"),TEXT("r.AmbientOcclusionLevels 0"),TEXT("r.SSR.Quality 0"),TEXT("r.ContactShadows 0"),
                    TEXT("r.MotionBlurQuality 0")}){GEngine->Exec(&World,Command);}
                // The camera's own post-process (the vision mist, whose coverage keeps gliding while paused) off too.
                for(TObjectIterator<UCameraComponent> It;It;++It){if(It->GetWorld()==&World){It->PostProcessBlendWeight=0.f;}}
                return true;
            }
            PC.HUDUI->bDevAimMarksOnly=false;PC.HUDUI->DevAimMarks.Reset();PC.CancelArmedCombat();
            return false;
        }
        const FPerfScene& Scene=PerfScenes[PerfScene];
        if(PerfStep==3)
        {
            if(bPerfAB&&(Scene.Marks.IsEmpty()||Scene.bLive)){++PerfScene;return true;}
            // Lay the scenario, then warm up (the reveal runs .45 s) until no shader compiles.
            PC.CancelArmedCombat();
            PC.HUDUI->DevAimMarks=Scene.Marks;PC.HUDUI->bDevAimMarksOnly=!Scene.bLive;
            if(Scene.bLive){Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);}
            PerfSamples.Reset();At=Now;PerfStep=4;return true;
        }
        if(PerfStep==4)
        {
            if(Now-At<1.5){return true;}
#if WITH_EDITOR
            if(GShaderCompilingManager&&GShaderCompilingManager->IsCompiling()){At=Now-1.;return true;}
#endif
            PerfShown=Carrier->ShownCount();
            if(bPerfAB){UGameplayStatics::SetGamePaused(&World,true);At=Now;PerfStep=7;return true;}
            PerfStep=5;return true;
        }
        if(PerfStep==5)
        {
            PerfSamples.Add({FApp::GetDeltaTime()*1000.,FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)),FPlatformTime::ToMilliseconds(GGameThreadTime),
                FPlatformTime::ToMilliseconds(GRenderThreadTime),FPlatformTime::ToMilliseconds(GRHIThreadTime),Carrier->DevTickMs,Carrier->DevPresentMs});
            if(PerfSamples.Num()<PerfFrames){return true;}
            ClosePerfScene(Scene);
            UE_LOG(LogTemp,Display,TEXT("LD_AIM_PERF_PROFILE_BEGIN %s"),*Scene.Name);
            GEngine->Exec(&World,TEXT("ProfileGPU"));
            At=Now;PerfStep=6;return true;
        }
        if(PerfStep==6)
        {
            if(Now-At<1.){return true;}
            UE_LOG(LogTemp,Display,TEXT("LD_AIM_PERF_PROFILE_END %s"),*Scene.Name);
            ++PerfScene;PerfStep=3;return true;
        }
        // The A/B shots of the paused frame (every shader compiled before each): new, ref (ld.Aim.Material), new again (the
        // floor: what two shots of one material differ by).
        if(FScreenshotRequest::IsScreenshotRequested()||Now-At<.5){return true;}
        IConsoleVariable* PassMaterial=IConsoleManager::Get().FindConsoleVariable(TEXT("ld.Aim.Material"));
        if(PerfStep==7||PerfStep==9||PerfStep==11)
        {
#if WITH_EDITOR
            if(GShaderCompilingManager&&GShaderCompilingManager->IsCompiling()){GShaderCompilingManager->FinishAllCompilation();At=Now;return true;}
#endif
            const TCHAR* Which=PerfStep==7?TEXT("new"):(PerfStep==9?TEXT("ref"):TEXT("new2"));
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output,TEXT("AB"),FString::Printf(TEXT("%s_%s.png"),*Scene.Name,Which)),false,false);
            At=Now;++PerfStep;return true;
        }
        if(PerfStep==8||PerfStep==10)
        {
            if(PassMaterial){PassMaterial->Set(PerfStep==8?*PerfRef:TEXT(""));}
            At=Now;++PerfStep;return true;
        }
        UGameplayStatics::SetGamePaused(&World,false);
        ++PerfScene;PerfStep=3;return true;
    }

    bool Tick(float)
    {
        const double Now=FPlatformTime::Seconds();
        if(LastTickAt>0.){const double Frame=Now-LastTickAt;PhaseLongest=FMath::Max(PhaseLongest,Frame);++PhaseTicks;PhaseOver100+=Frame>.1?1:0;}
        LastTickAt=Now;
        if(Now-Began>2400.){Check(false,TEXT("The aim capture finished in time"),FString::Printf(TEXT("stage %d step %d shot %d"),Stage,Step,Shot));return Finish();}
        ALDPlayerController* PC=Owner.Get();
        UWorld* World=PC?PC->GetWorld():nullptr;
        ALDGameState* GS=World?World->GetGameState<ALDGameState>():nullptr;
        if(!PC||!GS||!PC->GetLocalPlayer()){return true;}
        const FLDPublicMatchView& Match=GS->PublicMatch;
        if(Watch&&(Watch(*PC)||Now>WatchUntil)){Watch=nullptr;}
        if(bFirstTick)
        {
            // Engine start to the first ticked frame with a local player: the boot floor every capture pays.
            bFirstTick=false;PhaseBegan=GStartTime;Phase(TEXT("boot_to_first_frame"));
            if(bStills)
            {
                TWeakPtr<FAimCaptureProbe> Weak=AsShared();
                StillHook=UGameViewportClient::OnScreenshotCaptured().AddLambda([Weak](int32 Width,int32 Height,const TArray<FColor>& Bitmap)
                {if(TSharedPtr<FAimCaptureProbe> Self=Weak.Pin()){Self->OnStill(Width,Height,Bitmap);}});
            }
        }
        switch(Stage)
        {
        case 0:
            if(Match.Phase!=ELDMatchPhase::Lobby){return true;}
            if(bReview){ULDBasketballAnimInstance::bDevSkipLocalOnlyClips=true;}
            // The hotspot is pinned (the vision probe's choice, one that touches neither sight nor bodies), so every run's
            // banner and world match: a drawn typhoon or swap moves bodies and wind under the stills.
            if(ALDGameMode* Mode=PC->GetWorld()->GetAuthGameMode<ALDGameMode>()){Mode->DevDailyPreset=ELDDailyModifier::Contagion;}
            PC->SetDemoReady(true);At=Now;Stage=1;return true;
        case 1:
            if(Now-At<LobbyWait){return true;}
            PC->StartDemoMatch();At=Now;Stage=2;return true;
        case 2:
            if(Match.Phase==ELDMatchPhase::Development)
            {
                Phase(TEXT("lobby_to_field"));At=Now;Stage=3;Step=0;
                if(PC->HUDUI&&bStills){PC->HUDUI->bDevQuietLane=true;}
                SyncLoadHook=FCoreDelegates::OnSyncLoadPackage.AddLambda([](const FString& Package)
                {UE_LOG(LogTemp,Display,TEXT("LD_AIM_SYNC_LOAD package=%s"),*Package);});
                return true;
            }
            if(Match.Phase!=ELDMatchPhase::Rest||!PC->ReadOwnProgression()||Now-At<1.){return true;}
            Dev(*PC,ELDDevTestOp::SkipPreparation,0);At=Now;return true;
        case 3:
        {
            // One DEV request at a time, each retried until the room takes it: peace, free casts, three slots, the skills and
            // their cards (Q ground with 天女散花, W self with 碰瓷护身's shield, E's flight).
            // The fast path retries a refused request on the next 0.15 s instead of every 0.8 s.
            const double Gap=bStills?.85:.2;
            if(!PC->GetPawn()||PC->OwnerState.LifePhase!=ELDLifePhase::Alive||Now-At<1.){return true;}
            struct FRequest{ELDDevTestOp Op;int64 Amount;const TCHAR* Definition;uint8 Slot;};
            static const FRequest Requests[]={
                {ELDDevTestOp::SetPeaceful,1,nullptr,0},{ELDDevTestOp::SetNoCooldown,1,nullptr,0},{ELDDevTestOp::UnlockSlots,3,nullptr,0},
                {ELDDevTestOp::SetSkill,0,TEXT("craft_q_ground"),0},{ELDDevTestOp::SetSkill,0,TEXT("craft_w_self"),1},
                {ELDDevTestOp::SetSkill,0,TEXT("craft_e_directional"),2},{ELDDevTestOp::InstallCard,0,TEXT("build_fan_shot"),0},
                {ELDDevTestOp::InstallCard,0,TEXT("build_guard"),1}};
            if(Step<int32(UE_ARRAY_COUNT(Requests)))
            {
                const FRequest& Next=Requests[Step];
                if(Dev(*PC,Next.Op,Next.Amount,Next.Definition?FName(Next.Definition):NAME_None,Next.Slot)){++Step;}
                At=Now-Gap;return true;
            }
            if(Step==int32(UE_ARRAY_COUNT(Requests)))
            {
                // The same sunlit concrete street every run (the room spawns at random): beside the 小野 camp in the west field.
                ELDGrowthReason Reason=ELDGrowthReason::None;
                if(PC->SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,FVector(-6655.5,2419.2,1400.))!=0){++Step;}
                At=Now-Gap;return true;
            }
            At=Now;Stage=4;return true;
        }
        case 4:
        {
            // Every effect loaded and warmed before the first cast (the stills compare with warmed effects): what the
            // background load has not finished yet is finished here, logged as LD_VFX_LATE_SYNC need=aim_capture.
            if(ULDImpactFxSubsystem* Fx=World->GetSubsystem<ULDImpactFxSubsystem>()){Fx->FinishLoadingNow(TEXT("aim_capture"));}
            const FLDCombatEntryView* Q=PC->CombatView.Entries.FindByPredicate([](const FLDCombatEntryView& Each){return Each.Entry==ELDCombatEntry::Q;});
            const bool bReady=Q&&ELDDemoTargetMode(Q->TargetMode)==ELDDemoTargetMode::GroundPoint&&Q->GroundFanCount>=3;
            if(!bReady&&Now-At<15.){return true;}
            Check(bReady,TEXT("Q is a ground throw with 天女散花's three landings"),
                Q?FString::Printf(TEXT("mode %d fan %d"),int32(Q->TargetMode),int32(Q->GroundFanCount)):FString(TEXT("no Q")));
            Facts->SetStringField(TEXT("feet"),Feet(*PC).ToString());
            // Every aim mark once, then every shader they need finished before the first shot (an editor build compiles a
            // material on its first use; until then its decal draws nothing).
            Aim(*PC,Feet(*PC)+ScreenRight(*PC)*500.);PC->ActivateCombatEntry(ELDCombatEntry::Q);
            Phase(TEXT("setup"));
            BuildPlan();Stage=45;Step=0;Shot=0;At=Now;return true;
        }
        case 45:
        {
            // Every aim mark's material requested, then compiled (the fast path's marks are up within half a second).
            if(Now-At<(bStills?.6:1.5)){return true;}
            if(Step==0){PC->CancelArmedCombat();Aim(*PC,Feet(*PC)+ScreenRight(*PC)*600.);PC->ActivateCombatEntry(ELDCombatEntry::E);Step=1;At=Now;return true;}
#if WITH_EDITOR
            if(GShaderCompilingManager){GShaderCompilingManager->FinishAllCompilation();}
#endif
            PC->CancelArmedCombat();
            Phase(TEXT("shader_warm"));
            Stage=bPerf?70:5;Step=0;Shot=0;PerfStep=0;At=Now;return true;
        }
        case 70:
            // The perf scenarios alone (CaptureAimPreview.ps1 -Perf): no cell, sequence or board.
            if(RunPerf(*PC,*World,Now)){return true;}
            Phase(TEXT("perf"));
            return Finish();
        case 5:
            if(RunPlan(*PC,*World,Now)){return true;}
            EndCell();Phase(TEXT("plan_cells"));
            PC->CancelArmedCombat();
            // The stills path has no showcase.
            if(bStills||!Wanted(TEXT("showcase"))){Seq=0;SeqFrame=-1;Step=0;At=Now;Stage=60;return true;}
            BeginCell(TEXT("showcase"));
            ShowFrame=0;Stage=50;At=Now;
            // A fixed 1/30 s step while it records: the game moves one video frame per rendered frame, however slow the capture.
            FApp::SetUseFixedTimeStep(true);FApp::SetFixedDeltaTime(1./30.);
            return true;
        case 50:
        {
            // The showcase: one screenshot every rendered frame (the script runs the game on a fixed 30 fps step), one action
            // script by frame number, encoded to AimShowcase.mp4 by CaptureAimPreview.ps1.
            if(FScreenshotRequest::IsScreenshotRequested()){return true;}
            if(ShowFrame>=ShowcaseFrames){FApp::SetUseFixedTimeStep(false);PC->CancelArmedCombat();ShowCone(*PC,false);ShowObjectives(*PC,false);At=Now;Stage=51;return true;}
            Showcase(*PC,ShowFrame);
            HideRestricted(*World);
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output,TEXT("Showcase"),FString::Printf(TEXT("%05d.png"),ShowFrame)),true,false);
            ++ShowFrame;
            return true;
        }
        case 51:
            if(Now-At<.8){return true;}
            Facts->SetNumberField(TEXT("showcase_frames"),ShowFrame);
            EndCell();Phase(TEXT("showcase"));
            Seq=0;SeqFrame=-1;Step=0;At=Now;Stage=60;return true;
        case 60:
            // The pack indicators: each delivery aimed, wound up and released on a fixed 30 fps step, once as the caster sees
            // it and once as the other players see it (LDWorldLabels::bDevOwnAsThreat), every frame recorded.
            if(RunSequences(*PC,*World,Now)){return true;}
            LDWorldLabels::bDevOwnAsThreat=false;
            if(PC->HUDUI){PC->HUDUI->DevAimMarks.Reset();}
            FApp::SetUseFixedTimeStep(false);
            PC->CancelArmedCombat();
            EndCell();Phase(TEXT("sequences"));
            BuildTailPlan();Shot=0;Step=0;
            At=Now;Stage=61;return true;
        case 61:
            if(!Plan.IsEmpty()&&Now-At<(bStills?.3:1.)){return true;}
            if(RunPlan(*PC,*World,Now)){return true;}
            EndCell();Phase(TEXT("tail_cells"));
            // The board, result and return to the room: the full run's, or a cell named board.
            if(!Wanted(TEXT("board"))){return Finish();}
            BeginCell(TEXT("board"));
            At=Now;Stage=53;return true;
        case 53:
            if(Now-At<1.2){return true;}
            // The shield up (W's 碰瓷护身) and the scoreboard pinned open when the match is decided.
            Aim(*PC,Feet(*PC)+ScreenUp(*PC)*300.);
            PC->PressSkill(ELDCombatEntry::W);
            At=Now;Stage=6;Step=0;return true;
        case 6:
            if(Now-At<.45){return true;}
            if(Step==0&&PC->HUDUI){PC->HUDUI->DevPinScoreboard(true);PC->HUDUI->RefreshReadModel();Step=1;At=Now;return true;}
            if(Now-At<.6){return true;}
            HideRestricted(*World);
            if(Capture(TEXT("10_Board_Shield.png"))){return true;}
            Dev(*PC,ELDDevTestOp::DecideMatch,0);
            At=Now;Stage=7;return true;
        case 7:
            if(Match.Phase!=ELDMatchPhase::Results){if(Now-At>20.){Check(false,TEXT("The decided match reaches its result"));return Finish();}return true;}
            if(Now-At<2.5){return true;}
            HideRestricted(*World);
            if(Capture(TEXT("10b_Results.png"))){return true;}
            // Back to the room as the result's button takes everyone back.
            PC->ReturnDemoToLobby();
            At=Now;Stage=8;return true;
        case 8:
        {
            if(Match.Phase!=ELDMatchPhase::Lobby){if(Now-At>150.){Check(false,TEXT("The result returns to the room"));return Finish();}return true;}
            if(Now-At<3.){return true;}
            FString Why;
            const bool bClear=PC->HUDUI&&PC->HUDUI->DevCombatPresentationClear(Why);
            Check(bClear,TEXT("Back in the room no scoreboard, blur or status icon stays"),Why);
            HideRestricted(*World);
            if(Capture(TEXT("11_ReturnToRoom_Clean.png"))){return true;}
            return Finish();
        }
        default: return Finish();
        }
    }
};

void StartAimCaptureProbe(ALDPlayerController& PC)
{
    // The creations' network proof starts here too (it has its own switch, -LDNetCreationProbe): BeginPlay's DEV hook list
    // lives outside the probe files.
    StartNetCreationProbe(PC);
    if(!FParse::Param(FCommandLine::Get(),TEXT("LDAimCaptureProbe"))||!PC.GetLocalPlayer()||!PC.HasAuthority()){return;}
    auto Probe=MakeShared<FAimCaptureProbe>();Probe->Owner=&PC;
    Probe->bReview=FParse::Param(FCommandLine::Get(),TEXT("LDAimCaptureReview"));
    FParse::Value(FCommandLine::Get(),TEXT("LDAimCaptureOutput="),Probe->Output);
    if(Probe->Output.IsEmpty()){Probe->Output=FPaths::ProjectSavedDir()/TEXT("AimCapture");}
    // The fast check: -LDAimCaptureOnly=<cell,cell> (CaptureAimPreview.ps1 -Only), -LDAimCaptureStills, -LDAimCaptureSmoke.
    FString OnlyList;
    if(FParse::Value(FCommandLine::Get(),TEXT("LDAimCaptureOnly="),OnlyList,false))
    {
        TArray<FString> Names;OnlyList.ParseIntoArray(Names,TEXT(","),true);
        for(FString& Name:Names){Probe->Only.Add(Name.TrimStartAndEnd().ToLower());}
    }
    Probe->bStills=FParse::Param(FCommandLine::Get(),TEXT("LDAimCaptureStills"));
    Probe->bSmoke=FParse::Param(FCommandLine::Get(),TEXT("LDAimCaptureSmoke"));
    Probe->bPerf=FParse::Param(FCommandLine::Get(),TEXT("LDAimCapturePerf"));
    FParse::Value(FCommandLine::Get(),TEXT("LDAimCapturePerfFrames="),Probe->PerfFrames);
    Probe->PerfFrames=FMath::Clamp(Probe->PerfFrames,30,5000);
    FParse::Value(FCommandLine::Get(),TEXT("LDAimCaptureRef="),Probe->PerfRef);
    FParse::Value(FCommandLine::Get(),TEXT("LDAimCaptureLobbyWait="),Probe->LobbyWait);
    Probe->LobbyWait=FMath::Clamp(Probe->LobbyWait,.3,600.);
    // The board and trap cells read the combat log's creation lines.
    Probe->Tap=MakeUnique<FAimCaptureProbe::FCreationLogTap>();
    GLog->AddOutputDevice(Probe->Tap.Get());
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta){return Probe->Tick(Delta);}));
}
}
#endif
