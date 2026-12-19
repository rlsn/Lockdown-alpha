#include "Probes/LDAimCaptureProbe.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/PlayerCameraManager.h"
#include "Character/LDBasketballAnimInstance.h"
#include "Character/LDCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Development/LDDevTestProtocol.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Navigation/LDNavigationComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Probes/LDProbeReport.h"
#include "UI/LDAimDecals.h"
#include "UI/LDHUD.h"
#include "UnrealClient.h"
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
        if(Frame==170){PC.PressSkill(ELDCombatEntry::W);}
        if(Frame==185){ShowCone(PC,true);}
        if(Frame==212){ShowCone(PC,false);ShowObjectives(PC,true);}
    }
    bool bCapturing=false;

    bool Check(bool bPassed,const FString& Name,const FString& Detail=FString())
    {
        const TSharedRef<FJsonObject> Row=LDProbeReport::AddCheck(Checks,Name,bPassed);
        if(!Detail.IsEmpty()){Row->SetStringField(TEXT("detail"),Detail);}
        if(!bPassed&&Error.IsEmpty()){Error=Name+TEXT(": ")+Detail;}
        return bPassed;
    }
    bool Finish()
    {
        ULDBasketballAnimInstance::bDevSkipLocalOnlyClips=false;
        FApp::SetUseFixedTimeStep(false);
        auto Report=MakeShared<FJsonObject>();
        Report->SetBoolField(TEXT("passed"),Error.IsEmpty());Report->SetStringField(TEXT("error"),Error);
        Report->SetBoolField(TEXT("review"),bReview);
        Report->SetNumberField(TEXT("stage"),Stage);Report->SetArrayField(TEXT("checks"),Checks);Report->SetArrayField(TEXT("screenshots"),Shots);
        Report->SetObjectField(TEXT("facts"),Facts);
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
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output,Name),true,false);
            Shots.Add(MakeShared<FJsonValueString>(Name));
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
    static int32 StandingShown(UWorld& World,int32& Arcs)
    {
        int32 Walls=0;Arcs=0;
        for(TActorIterator<ALDAimDecalsActor> It(&World);It;++It){Walls+=It->ShownWallCount();Arcs+=It->ShownArcCount();}
        return Walls;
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
    // A monster's cone warning (the authority's cone looks are monster skills): a cone mark laid with the frame's own.
    static void ShowCone(ALDPlayerController& PC,bool bShow)
    {
        if(!PC.HUDUI){return;}
        PC.HUDUI->DevAimMarks.Reset();
        if(!bShow){return;}
        LDAimDecal::FMark Cone;Cone.Kind=LDAimDecal::EKind::Cone;Cone.At=Feet(PC)+ScreenRight(PC)*560.+FVector(0,0,3);
        Cone.Along=-ScreenRight(PC);Cone.RadiusCm=480.f;Cone.HalfAngleDeg=32.f;Cone.Ink=FLinearColor(1.f,.32f,.12f,.92f);
        PC.HUDUI->DevAimMarks.Add(Cone);
    }
    struct FShot
    {
        FString Name;
        double Settle=.6;
        // -1: no check; 0: no decal may show; >0: at least this many.
        int32 Decals=-1;
        TFunction<void(ALDPlayerController&)> Setup;
    };
    TArray<FShot> Plan;
    bool RunPlan(ALDPlayerController& PC,UWorld& World,double Now)
    {
        if(Shot>=Plan.Num()){return false;}
        FShot& Next=Plan[Shot];
        if(Step==0)
        {
            if(Next.Setup){Next.Setup(PC);}
            Due=Now+Next.Settle;Step=1;return true;
        }
        if(Now<Due){return true;}
        // A pause between shots captures nothing.
        if(Next.Name.IsEmpty()){Step=0;++Shot;return Shot<Plan.Num();}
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
        const auto Add=[this](const TCHAR* Name,double Settle,int32 Decals,TFunction<void(ALDPlayerController&)> Setup)
        {FShot& Each=Plan.AddDefaulted_GetRef();Each.Name=Name;Each.Settle=Settle;Each.Decals=Decals;Each.Setup=MoveTemp(Setup);};
        Add(TEXT("00_Idle_NoRings.png"),.8,0,[](ALDPlayerController& PC){PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*400.);});
        Add(TEXT("01_Q_Fan_Near.png"),.6,3,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenRight(PC)*230.);PC.ActivateCombatEntry(ELDCombatEntry::Q);});
        Add(TEXT("02_Q_Fan_Far.png"),.6,3,[this](ALDPlayerController& PC)
        {
            Aim(PC,Feet(PC)+ScreenRight(PC)*600.);
            // The landings stand off the ground: a wall round each, an arc from the hand to each (天女散花's three).
            int32 Arcs=0;
            const int32 Walls=StandingShown(*PC.GetWorld(),Arcs);
            Check(Walls>=3&&Arcs>=3,TEXT("02: each landing stands its wall and arc"),FString::Printf(TEXT("walls=%d arcs=%d"),Walls,Arcs));
        });
        Add(TEXT("03_Q_Fan_Overreach.png"),.6,1,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenRight(PC)*900.+ScreenUp(PC)*120.);});
        Add(TEXT("04_E_Corridor.png"),.6,2,[](ALDPlayerController& PC)
        {PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*500.+ScreenUp(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::E);});
        Add(TEXT("05_AttackMove.png"),.6,1,[](ALDPlayerController& PC){PC.CancelArmedCombat();PC.ArmAttackMove();});
        // Q thrown 450 cm off (a 212 ms windup: the Cobalt gather), its windup and its release.
        Add(TEXT("06_Q_Cast_Windup.png"),.0,-1,[](ALDPlayerController& PC)
        {PC.CancelArmedCombat();Aim(PC,Feet(PC)+ScreenRight(PC)*450.);PC.ActivateCombatEntry(ELDCombatEntry::Q);PC.ConfirmArmedCombat();});
        Add(TEXT("07_Q_Cast_Release.png"),.32,-1,nullptr);
        // W self (150 ms) fired on its press once Q is done: the press flash of its area, then the nova on its release.
        Add(TEXT(""),1.2,-1,[](ALDPlayerController& PC){Aim(PC,Feet(PC)+ScreenUp(PC)*300.);});
        Add(TEXT("08_W_Self_Press.png"),.06,1,[](ALDPlayerController& PC){PC.PressSkill(ELDCombatEntry::W);});
        Add(TEXT("09_W_Self_Release.png"),.2,-1,nullptr);
        Add(TEXT("12_Cone_Warning.png"),.5,1,[](ALDPlayerController& PC){PC.CancelArmedCombat();ShowCone(PC,true);});
        Add(TEXT("13_Airdrop_And_Circle.png"),1.,-1,[this](ALDPlayerController& PC){ShowCone(PC,false);ShowObjectives(PC,true);});
        Add(TEXT(""),.1,-1,[this](ALDPlayerController& PC){ShowObjectives(PC,false);});
    }

    bool Tick(float)
    {
        const double Now=FPlatformTime::Seconds();
        if(Now-Began>840.){Check(false,TEXT("The aim capture finished in time"),FString::Printf(TEXT("stage %d step %d shot %d"),Stage,Step,Shot));return Finish();}
        ALDPlayerController* PC=Owner.Get();
        UWorld* World=PC?PC->GetWorld():nullptr;
        ALDGameState* GS=World?World->GetGameState<ALDGameState>():nullptr;
        if(!PC||!GS||!PC->GetLocalPlayer()){return true;}
        const FLDPublicMatchView& Match=GS->PublicMatch;
        switch(Stage)
        {
        case 0:
            if(Match.Phase!=ELDMatchPhase::Lobby){return true;}
            if(bReview){ULDBasketballAnimInstance::bDevSkipLocalOnlyClips=true;}
            PC->SetDemoReady(true);At=Now;Stage=1;return true;
        case 1:
            if(Now-At<.3){return true;}
            PC->StartDemoMatch();At=Now;Stage=2;return true;
        case 2:
            if(Match.Phase==ELDMatchPhase::Development){At=Now;Stage=3;Step=0;return true;}
            if(Match.Phase!=ELDMatchPhase::Rest||!PC->ReadOwnProgression()||Now-At<1.){return true;}
            Dev(*PC,ELDDevTestOp::SkipPreparation,0);At=Now;return true;
        case 3:
        {
            // One DEV request at a time, each retried until the room takes it: peace, free casts, three slots, the skills and
            // their cards (Q ground with 天女散花, W self with 碰瓷护身's shield, E's flight).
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
                At=Now-.2;return true;
            }
            if(Step==int32(UE_ARRAY_COUNT(Requests)))
            {
                // The same sunlit concrete street every run (the room spawns at random): beside the 小野 camp in the west field.
                ELDGrowthReason Reason=ELDGrowthReason::None;
                if(PC->SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,FVector(-6655.5,2419.2,1400.))!=0){++Step;}
                At=Now-.2;return true;
            }
            At=Now;Stage=4;return true;
        }
        case 4:
        {
            const FLDCombatEntryView* Q=PC->CombatView.Entries.FindByPredicate([](const FLDCombatEntryView& Each){return Each.Entry==ELDCombatEntry::Q;});
            const bool bReady=Q&&ELDDemoTargetMode(Q->TargetMode)==ELDDemoTargetMode::GroundPoint&&Q->GroundFanCount>=3;
            if(!bReady&&Now-At<15.){return true;}
            Check(bReady,TEXT("Q is a ground throw with 天女散花's three landings"),
                Q?FString::Printf(TEXT("mode %d fan %d"),int32(Q->TargetMode),int32(Q->GroundFanCount)):FString(TEXT("no Q")));
            Facts->SetStringField(TEXT("feet"),Feet(*PC).ToString());
            // Every aim mark once, then every shader they need finished before the first shot (an editor build compiles a
            // material on its first use; until then its decal draws nothing).
            Aim(*PC,Feet(*PC)+ScreenRight(*PC)*500.);PC->ActivateCombatEntry(ELDCombatEntry::Q);
            BuildPlan();Stage=45;Step=0;Shot=0;At=Now;return true;
        }
        case 45:
        {
            if(Now-At<1.5){return true;}
            if(Step==0){PC->CancelArmedCombat();Aim(*PC,Feet(*PC)+ScreenRight(*PC)*600.);PC->ActivateCombatEntry(ELDCombatEntry::E);Step=1;At=Now;return true;}
#if WITH_EDITOR
            if(GShaderCompilingManager){GShaderCompilingManager->FinishAllCompilation();}
#endif
            PC->CancelArmedCombat();
            Stage=5;Step=0;Shot=0;At=Now;return true;
        }
        case 5:
            if(RunPlan(*PC,*World,Now)){return true;}
            PC->CancelArmedCombat();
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
            // The same Q with a fire card (烈焰): its aim and its windup turn fire together (one colour per skill).
            if(Dev(*PC,ELDDevTestOp::InstallCard,0,FName(TEXT("build_blaze")),0)){At=Now;Stage=52;Step=0;}
            return true;
        case 52:
            if(Now-At<1.2){return true;}
            if(Step==0)
            {
                const uint8 Element=PC->HUDUI?PC->HUDUI->OwnEntryElement(ELDCombatEntry::Q):0;
                Check(Element==1,TEXT("烈焰 makes Q a fire skill"),FString::Printf(TEXT("element %d"),int32(Element)));
                Aim(*PC,Feet(*PC)+ScreenRight(*PC)*600.);PC->ActivateCombatEntry(ELDCombatEntry::Q);Step=1;At=Now-.6;return true;
            }
            if(Step==1)
            {
                HideRestricted(*World);
                if(Capture(TEXT("14_Q_Element_Fire_Aim.png"))){return true;}
                Aim(*PC,Feet(*PC)+ScreenRight(*PC)*450.);PC->ConfirmArmedCombat();Step=2;At=Now-1.2;return true;
            }
            HideRestricted(*World);
            if(Capture(TEXT("14b_Q_Element_Fire_Windup.png"))){return true;}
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
    if(!FParse::Param(FCommandLine::Get(),TEXT("LDAimCaptureProbe"))||!PC.GetLocalPlayer()||!PC.HasAuthority()){return;}
    auto Probe=MakeShared<FAimCaptureProbe>();Probe->Owner=&PC;
    Probe->bReview=FParse::Param(FCommandLine::Get(),TEXT("LDAimCaptureReview"));
    FParse::Value(FCommandLine::Get(),TEXT("LDAimCaptureOutput="),Probe->Output);
    if(Probe->Output.IsEmpty()){Probe->Output=FPaths::ProjectSavedDir()/TEXT("AimCapture");}
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta){return Probe->Tick(Delta);}));
}
}
#endif
