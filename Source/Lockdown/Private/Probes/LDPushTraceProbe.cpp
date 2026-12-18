// DEV-only per-frame trace of forced pushes on the Listen Host (Scripts/CapturePushTrace.ps1). Inert unless -LDPushTrace is on
// the command line; -LDPushTraceOutput names the evidence folder.
//
// In a solo room (opening rest skipped, peace and invulnerability on) the probe places the own contender beside a camp member
// and pushes each of them through the forced-push path every push uses (ULDCharacterMovementComponent::StartDemoDash with
// bKnockback), once alone and once chained (a second push before the first ends). Every rendered frame, after all actors have
// ticked, it records the authority capsule's foot and the shown mesh of the same body: the own body's SharedBody mesh, and for
// the camp member the observed proxy the host's relay presents (its interpolated pose and its mesh). PushTrace.csv has one row
// per frame; the log prints each row as LD_PUSH_TRACE.
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDGrowthProtocol.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Probes/LDProbeReport.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDWorldViewRelay.h"

namespace LDPushTrace
{
// One push experiment: who is pushed, how far, how long; Chain > 0 sends a second identical push that many seconds later.
struct FPlan
{
    const TCHAR* Name;
    bool bCamp;
    double Cm;
    double Seconds;
    double ChainAfter;
};

static const FPlan Plans[]={
    {TEXT("contender_single"),false,320.,.4,0.},
    {TEXT("contender_chain"),false,320.,.4,.16},
    {TEXT("camp_single"),true,320.,.4,0.},
    {TEXT("camp_chain"),true,320.,.4,.16},
};

class FProbe : public TSharedFromThis<FProbe>
{
public:
    TWeakObjectPtr<UWorld> World;
    FString Output;
    FString Error;
    double Began=FPlatformTime::Seconds();
    double At=0;
    int32 Stage=0, Step=0, PlanIndex=0;
    FDelegateHandle PostTick;
    TWeakObjectPtr<ALDCharacter> Camp;
    FGuid CampHandle;
    uint32 CampEpoch=0;
    // The running experiment.
    TWeakObjectPtr<ALDCharacter> Subject;
    FVector Way=FVector::ZeroVector;
    double PushAt=-1, ChainAt=-1;
    bool bChained=false;
    int64 Frame=0;
    TArray<FString> Rows;

    static USkeletalMeshComponent* MeshOf(const USceneComponent* Root)
    {
        if (!Root) { return nullptr; }
        TArray<USceneComponent*> Children;
        Root->GetChildrenComponents(true,Children);
        for (USceneComponent* Child : Children) { if (auto* Mesh=Cast<USkeletalMeshComponent>(Child)) { return Mesh; } }
        return nullptr;
    }

    bool Fail(const FString& Why)
    {
        if (Error.IsEmpty()) { Error=Why; }
        return Finish();
    }

    bool Finish()
    {
        if (PostTick.IsValid()) { FWorldDelegates::OnWorldPostActorTick.Remove(PostTick); PostTick.Reset(); }
        FString Text=TEXT("plan,frame,real_s,dt_ms,since_push_ms,capsule_x,capsule_y,capsule_along,capsule_step_cm,visual_x,visual_y,visual_along,")
            TEXT("visual_step_cm,mesh_x,mesh_y,mesh_step_cm,shown_minus_capsule_cm,dashing,velocity_along\n");
        Text+=FString::Join(Rows,TEXT("\n"));
        FFileHelper::SaveStringToFile(Text,*FPaths::Combine(Output,TEXT("PushTrace.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        const TSharedRef<FJsonObject> Report=MakeShared<FJsonObject>();
        Report->SetBoolField(TEXT("passed"),Error.IsEmpty());Report->SetStringField(TEXT("error"),Error);Report->SetNumberField(TEXT("rows"),Rows.Num());
        LDProbeReport::Publish(Report,FPaths::Combine(Output,TEXT("PushTrace.json")));
        UE_LOG(LogTemp,Display,TEXT("LD_PUSH_TRACE_DONE rows=%d error=%s"),Rows.Num(),*Error);
        FPlatformMisc::RequestExit(false);
        return false;
    }

    // Per rendered frame on the host, after every actor ticked: where the capsule and the shown body stand.
    FVector LastCapsule=FVector(NAN), LastVisual=FVector(NAN), LastMesh=FVector(NAN);
    double LastReal=0;
    void Sample(UWorld* InWorld, ELevelTick, float Delta)
    {
        if (InWorld!=World.Get() || PushAt<0) { return; }
        ALDCharacter* Body=Subject.Get();
        if (!Body) { return; }
        const double Real=FPlatformTime::Seconds();
        const FVector Capsule=Body->GetActorLocation()-FVector(0,0,Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        FVector Visual=FVector(NAN), MeshAt=FVector(NAN);
        if (!Plans[PlanIndex].bCamp)
        {
            const auto* Shown=Body->FindComponentByClass<ULDHumanoidVisualComponent>();
            if (Shown) { Visual=Shown->GetComponentLocation(); }
            if (const auto* Mesh=MeshOf(Shown)) { MeshAt=Mesh->GetComponentLocation(); }
        }
        else if (auto* PC=Cast<ALDPlayerController>(InWorld->GetFirstPlayerController()))
        {
            if (const ALDWorldViewRelay* Relay=PC->LocalView())
            {
                FVector Presented;
                if (Relay->ReadPresentedLocation(CampHandle,CampEpoch,Presented)) { Visual=Presented; }
                if (const auto* Mesh=MeshOf(Relay->ReadPresentedBody(CampHandle,CampEpoch))) { MeshAt=Mesh->GetComponentLocation(); }
            }
        }
        const auto Along=[this](const FVector& P) { return FVector::DotProduct(FVector(P.X,P.Y,0),Way); };
        const auto StepOf=[&Along](const FVector& Now, const FVector& Last) { return Last.ContainsNaN()||Now.ContainsNaN() ? 0. : Along(Now)-Along(Last); };
        const auto* Move=Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
        const double ShownGap=MeshAt.ContainsNaN() ? -1. : FVector::Dist2D(MeshAt,Capsule);
        const FString Row=FString::Printf(TEXT("%s,%lld,%.4f,%.2f,%.1f,%.2f,%.2f,%.2f,%.3f,%.2f,%.2f,%.2f,%.3f,%.2f,%.2f,%.3f,%.2f,%d,%.1f"),
            Plans[PlanIndex].Name,Frame,Real,LastReal>0 ? (Real-LastReal)*1000. : Delta*1000.,(Real-PushAt)*1000.,
            Capsule.X,Capsule.Y,Along(Capsule),StepOf(Capsule,LastCapsule),Visual.X,Visual.Y,Along(Visual),StepOf(Visual,LastVisual),
            MeshAt.X,MeshAt.Y,StepOf(MeshAt,LastMesh),ShownGap,Move&&Move->IsDashing()?1:0,Move?FVector::DotProduct(Move->Velocity,Way):0.);
        Rows.Add(Row);
        UE_LOG(LogTemp,Log,TEXT("LD_PUSH_TRACE %s"),*Row);
        ++Frame;
        LastCapsule=Capsule; LastVisual=Visual; LastMesh=MeshAt; LastReal=Real;
    }

    // The planar direction from Foot with the most legal push ground (at least Need cm when any has it).
    static FVector OpenWay(UWorld& InWorld, const ALDCharacter& Body, double Need, double& OutRoom)
    {
        OutRoom=0;
        FVector Best=FVector(1,0,0);
        const auto* Registry=InWorld.GetSubsystem<ULDMapRegistry>();
        if (!Registry) { return Best; }
        const FVector Foot=Body.GetActorLocation()-FVector(0,0,Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        for (int32 Index=0; Index<16; ++Index)
        {
            const FVector Dir=FVector(1,0,0).RotateAngleAxis(22.5*Index,FVector::UpVector);
            // No other body in the corridor: a push stops at the first body it meets.
            bool bCrowded=false;
            for (TActorIterator<ALDCharacter> It(&InWorld); It && !bCrowded; ++It)
            {
                if (*It==&Body) { continue; }
                const FVector Gap=It->GetActorLocation()-Body.GetActorLocation();
                const double Ahead=FVector::DotProduct(FVector(Gap.X,Gap.Y,0),Dir);
                bCrowded=Ahead>-60. && Ahead<Need+120. && FMath::Abs(FVector::CrossProduct(FVector(Gap.X,Gap.Y,0),Dir).Z)<110.;
            }
            if (bCrowded) { continue; }
            double Cm=0;
            FString Ignored;
            if (ULDCharacterMovementComponent::LandedDashDistance(*Registry,Foot,Dir,Need,Body.GetCapsuleComponent()->GetCollisionShape(),Cm,Ignored,true)
                && Cm>OutRoom) { OutRoom=Cm; Best=Dir; }
        }
        return Best;
    }

    bool Push(ALDCharacter& Body, const FPlan& Plan)
    {
        auto* Move=Cast<ULDCharacterMovementComponent>(Body.GetCharacterMovement());
        FString PushError;
        if (!Move || !Move->StartDemoDash(Way,Plan.Cm,Plan.Seconds,PushError,true)) { return Fail(TEXT("Push refused: ")+PushError); }
        return true;
    }

    bool Tick(float)
    {
        const double Now=FPlatformTime::Seconds();
        if (Now-Began>400.) { return Fail(FString::Printf(TEXT("Timed out at stage %d plan %d"),Stage,PlanIndex)); }
        UWorld* InWorld=World.Get();
        if (!InWorld)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                if (Context.WorldType==EWorldType::Game || Context.WorldType==EWorldType::PIE) { InWorld=Context.World(); }
            }
            ALDPlayerController* First=InWorld ? Cast<ALDPlayerController>(InWorld->GetFirstPlayerController()) : nullptr;
            if (!First || !First->HasAuthority() || !First->GetLocalPlayer()) { return true; }
            World=InWorld;
            PostTick=FWorldDelegates::OnWorldPostActorTick.AddSP(this,&FProbe::Sample);
        }
        auto* PC=Cast<ALDPlayerController>(InWorld->GetFirstPlayerController());
        auto* GS=InWorld->GetGameState<ALDGameState>();
        auto* Mode=InWorld->GetAuthGameMode<ALDGameMode>();
        if (!PC || !GS || !Mode) { return true; }
        ELDGrowthReason Reason=ELDGrowthReason::None;
        const ELDMatchPhase Phase=GS->PublicMatch.Phase;
        switch (Stage)
        {
        case 0:
            if (Phase!=ELDMatchPhase::Lobby) { return true; }
            PC->SetDemoReady(true); At=Now; Stage=1; return true;
        case 1:
            if (Now-At<.3) { return true; }
            PC->StartDemoMatch(); At=Now; Stage=2; return true;
        case 2:
            if (Phase==ELDMatchPhase::Development) { At=Now; Stage=3; return true; }
            if (Phase!=ELDMatchPhase::Rest || Now-At<1.) { return true; }
            PC->SubmitDevTest(ELDDevTestOp::SkipPreparation,0,Reason); At=Now; return true;
        case 3:
            if (!PC->GetPawn() || PC->OwnerState.LifePhase!=ELDLifePhase::Alive || Now-At<1.5) { return true; }
            if (Step==0) { if (PC->SubmitDevTest(ELDDevTestOp::SetPeaceful,1,Reason)) { Step=1; At=Now; } return true; }
            if (Step==1) { if (PC->SubmitDevTest(ELDDevTestOp::SetInvulnerable,1,Reason)) { Step=2; At=Now; } return true; }
        {
            // The nearest camp member to the own body; the own body is placed beside it so the host's relay shows it.
            const ALDCharacter* Own=Cast<ALDCharacter>(PC->GetPawn());
            double Best=MAX_dbl;
            for (TActorIterator<ALDCharacter> It(InWorld); It; ++It)
            {
                FLDCombatBodyRef Ref;
                if (*It==Own || !Mode->ReadBodyRef(**It,Ref) || Ref.Victim.Kind!=ELDVictimKind::CampMember) { continue; }
                const double Far=FVector::Dist2D(It->GetActorLocation(),Own->GetActorLocation());
                if (Far<Best) { Best=Far; Camp=*It; }
            }
            if (!Camp.IsValid()) { if (Now-At>20.) { return Fail(TEXT("No camp member in the field")); } return true; }
            double Room=0;
            const FVector Side=OpenWay(*InWorld,*Camp,250.,Room);
            const FVector Site=Camp->GetActorLocation()-FVector(0,0,Camp->GetCapsuleComponent()->GetScaledCapsuleHalfHeight())+Side*FMath::Min(Room,250.);
            PC->SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,Site+FVector(0,0,120));
            At=Now; Stage=4; Step=0; return true;
        }
        case 4:
        {
            if (Now-At<2.5) { return true; }
            // The camp member's observed handle: the unit of the current frame standing on its foot.
            const ALDWorldViewRelay* Relay=PC->LocalView();
            const FLDObservedFrameRead Read=Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
            if (!Read.Frame || !Camp.IsValid()) { if (Now-At>15.) { return Fail(TEXT("The host relay has no frame")); } return true; }
            const FVector Foot=Camp->GetActorLocation()-FVector(0,0,Camp->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            double Best=60.;
            for (const FLDObservedUnitView& Unit : Read.Frame->Units)
            {
                const double Far=FVector::Dist2D(FVector(Unit.FeetCm),Foot);
                if (Far<Best) { Best=Far; CampHandle=Unit.Handle; CampEpoch=Unit.ObservationEpoch; }
            }
            if (!CampHandle.IsValid()) { if (Now-At>15.) { return Fail(TEXT("The host relay never showed the camp member")); } return true; }
            UE_LOG(LogTemp,Display,TEXT("LD_PUSH_TRACE_SETUP camp=%s own=%s"),*Camp->GetActorLocation().ToCompactString(),
                *PC->GetPawn()->GetActorLocation().ToCompactString());
            At=Now; Stage=5; Step=0; return true;
        }
        case 5:
        {
            if (PlanIndex>=UE_ARRAY_COUNT(Plans)) { return Finish(); }
            const FPlan& Plan=Plans[PlanIndex];
            ALDCharacter* Body=Plan.bCamp ? Camp.Get() : Cast<ALDCharacter>(PC->GetPawn());
            if (!Body) { return Fail(TEXT("The pushed body is gone")); }
            if (Step==0)
            {
                if (Now-At<1.) { return true; }
                double Room=0;
                Way=OpenWay(*InWorld,*Body,Plan.Cm*(Plan.ChainAfter>0 ? 2. : 1.),Room);
                UE_LOG(LogTemp,Display,TEXT("LD_PUSH_TRACE_PLAN %s way=%s room=%.0f"),Plan.Name,*Way.ToCompactString(),Room);
                Subject=Body; Frame=0; LastCapsule=LastVisual=LastMesh=FVector(NAN); LastReal=0;
                // A few still frames before the push.
                PushAt=Now+.25; ChainAt=Plan.ChainAfter>0 ? PushAt+Plan.ChainAfter : -1; bChained=false;
                Step=1; return true;
            }
            if (Step==1)
            {
                if (Now<PushAt) { return true; }
                PushAt=Now;
                if (ChainAt>0) { ChainAt=Now+Plan.ChainAfter; }
                if (!Push(*Body,Plan)) { return false; }
                Step=2; return true;
            }
            if (Step==2 && ChainAt>0 && !bChained && Now>=ChainAt)
            {
                bChained=true;
                UE_LOG(LogTemp,Display,TEXT("LD_PUSH_TRACE_CHAIN %s at=%.1fms"),Plan.Name,(Now-PushAt)*1000.);
                if (!Push(*Body,Plan)) { return false; }
                return true;
            }
            if (Now-PushAt<Plan.Seconds+(ChainAt>0 ? Plan.ChainAfter : 0.)+.6) { return true; }
            PushAt=-1; Subject.Reset(); ++PlanIndex; Step=0; At=Now;
            return true;
        }
        default:
            return Finish();
        }
    }
};

static FDelayedAutoRegisterHelper Register(EDelayedRegisterRunPhase::EndOfEngineInit,[]
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("LDPushTrace"))) { return; }
    TSharedRef<FProbe> Probe=MakeShared<FProbe>();
    FParse::Value(FCommandLine::Get(),TEXT("LDPushTraceOutput="),Probe->Output);
    if (Probe->Output.IsEmpty()) { Probe->Output=FPaths::ProjectSavedDir()/TEXT("PushTrace"); }
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta) { return Probe->Tick(Delta); }));
});
}
#endif
