#include "Development/LDDemoContentDefinitions.h"
#include "Character/LDBasketballAnimInstance.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Art/LDArtCatalog.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBasketballRuntimeTest,"Lockdown.Rules.Art.BasketballRuntime",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)

bool FLDBasketballRuntimeTest::RunTest(const FString& Parameters)
{
    auto* Catalog=LoadObject<ULDArtCatalog>(nullptr,ULDArtCatalog::AssetPath);FString Error;FLDArtResolved Resolved;
    if(!TestNotNull(TEXT("Production art catalog"),Catalog)||!TestTrue(TEXT("Production catalog resolves: ")+Error,Catalog->Resolve(Resolved,Error))){return false;}
    const auto* Body=Resolved.ForSeat(0);
    if(!TestNotNull(TEXT("Production player body"),Body)||!TestNotNull(TEXT("Production basketball bank"),Body->BasketballMotion.Get())){return false;}
    for(int32 Seat=0;Seat<LDArt::SeatCount;++Seat)
    {TestTrue(TEXT("Every production player seat uses the same basketball presentation bank"),Resolved.ForSeat(Seat)->BasketballMotion==Body->BasketballMotion);}
    auto* Motion=Body->BasketballMotion.Get();
    TestTrue(TEXT("Default idle is a basketball stance, not a generic idle"),Body->Find(ELDArtAnim::Idle)->Sequence==Motion->Idle[0].Animation);
    TestTrue(TEXT("Default run is the retained right-hand dribble"),Body->Find(ELDArtAnim::Run)->Sequence==Motion->Run[0].Animation);
    TestTrue(TEXT("Default attack is the retained single-hand pass"),Body->Find(ELDArtAnim::Attack)->Sequence==Motion->Passes[0].Animation);
    TestTrue(TEXT("Default cast is the retained gathered shot"),Body->Find(ELDArtAnim::Cast)->Sequence==Motion->StandingShots[0].Animation);
    for(const auto* Bank:{&Motion->Passes,&Motion->StandingShots,&Motion->MovingShots}){for(const auto& Clip:*Bank)
    {
        for(float Delay:{.05f,.12f,.4f,1.2f})
        {
            TestTrue(TEXT("Each authored clip releases exactly at the existing action delay at all tested speeds"),
                FMath::IsNearlyEqual(LDBasketballMotion::SampleTime(Clip,Delay,Delay),Clip.Release,1.e-5f));
            TestTrue(TEXT("The recovery also completes on its original scaled window"),
                FMath::IsNearlyEqual(LDBasketballMotion::SampleTime(Clip,LDBasketballMotion::Duration(Clip,Delay),Delay),Clip.End,1.e-5f));
        }
    }}
    auto* World=UEditorLoadingAndSavingUtils::NewBlankMap(false);
    ON_SCOPE_EXIT{UEditorLoadingAndSavingUtils::NewBlankMap(false);};
    auto* Owner=World->SpawnActor<AActor>();
    auto* Capsule=NewObject<UCapsuleComponent>(Owner);
    Owner->SetRootComponent(Capsule);
    Capsule->SetHiddenInGame(true);
    Capsule->RegisterComponent();
    auto* Visual=NewObject<ULDHumanoidVisualComponent>(Owner);
    Visual->SetupAttachment(Capsule);
    Visual->RegisterComponent();
    auto* Mesh=Visual->Mesh.Get();auto* Ball=Visual->Basketball.Get();
    TestTrue(TEXT("A body without a look keeps its art mesh inactive and unticked"),Mesh->IsRegistered()&&!Mesh->IsActive()&&!Mesh->IsComponentTickEnabled());
    Visual->ApplyLook(Body,FLinearColor::White,TEXT("Basketball runtime fixture"));
    TestTrue(TEXT("Applying a look activates the art mesh and its tick"),Mesh->IsActive()&&Mesh->IsComponentTickEnabled());
    Mesh->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    auto* Animation=Cast<ULDBasketballAnimInstance>(Mesh->GetAnimInstance());
    if(!TestNotNull(TEXT("The production visual, including proxy owners that are not Pawns, installs the runtime graph"),Animation)){return false;}
    TestTrue(TEXT("The graph belongs to the runtime module"),Animation->GetClass()->GetPathName().StartsWith(TEXT("/Script/Lockdown.")));
    TestEqual(TEXT("Basketball never adds pawn or target collision"),Ball->GetCollisionEnabled(),ECollisionEnabled::NoCollision);
    TestFalse(TEXT("Basketball never changes navigation export"),Ball->CanEverAffectNavigation());
    const FTransform Before=Owner->GetActorTransform();
    const auto Evaluate=[&](){Mesh->TickAnimation(1.f/60,false);Mesh->RefreshBoneTransforms();};
    Animation->Prepare(1,500,0,LDBodyMotion::EAction::None,0,.2f,0,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("A visible player draws a correctly sized ball despite the hidden capsule"),
        Ball->IsVisible()&&!Ball->bHiddenInGame&&Ball->GetStaticMesh()
        &&FMath::IsNearlyEqual(Ball->GetComponentScale().GetAbsMax()*Ball->GetStaticMesh()->GetBoundingBox().GetExtent().GetMax(),
            Motion->BallRadiusCm,.5));
    const FVector InitialBall=Ball->GetComponentLocation();
    Animation->Prepare(1.1,500,0,LDBodyMotion::EAction::None,0,.2f,0,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("Dribbling follows the retained pose/ball curves"),FVector::Distance(InitialBall,Ball->GetComponentLocation())>1);
    const float PosedHeight=Mesh->GetSocketLocation(TEXT("head")).Z-FMath::Min(Mesh->GetSocketLocation(TEXT("foot_l")).Z,Mesh->GetSocketLocation(TEXT("foot_r")).Z);
    TestTrue(TEXT("Retained root scale produces a human-size pose on the current production skeleton"),PosedHeight>80&&PosedHeight<220);
    const FName Pelvis(TEXT("pelvis"));
    const FVector PelvisForward=Mesh->GetSocketTransform(Pelvis,RTS_Component).GetRotation().UnrotateVector(FVector::YAxisVector);
    FVector PreviousForward=FVector::YAxisVector;
    bool bUsedSpin=false;
    double MinForwardDot=1, MinStepDot=1;
    for(int32 Frame=0;Frame<=37;++Frame)
    {
        Animation->Prepare(1.2+Frame/60.,500,180,LDBodyMotion::EAction::None,0,.2f,0,nullptr,0,false,true);
        Evaluate();
        bUsedSpin|=Animation->CurrentAction()&&Animation->CurrentAction()->GetName().Contains(TEXT("Spin_Move"));
        const FVector Forward=Mesh->GetSocketTransform(Pelvis,RTS_Component).GetRotation().RotateVector(PelvisForward).GetSafeNormal2D();
        MinForwardDot=FMath::Min(MinForwardDot,Forward.Y);
        MinStepDot=FMath::Min(MinStepDot,FVector::DotProduct(PreviousForward,Forward));
        PreviousForward=Forward;
    }
    TestTrue(TEXT("An abrupt running reversal uses the retained spin footwork"),Animation->TurnCount()==1&&bUsedSpin);
    AddInfo(FString::Printf(TEXT("BASKETBALL_TURN pose_forward_dot=%.3f frame_to_frame_dot=%.3f"),MinForwardDot,MinStepDot));
    TestTrue(TEXT("The blended turn stays facing forward in mesh space and crosses the authored half-turn without snapping"),
        MinForwardDot>.5&&MinStepDot>.85);
    Animation->Prepare(2,500,180,LDBodyMotion::EAction::Attack,.12f,.12f,2,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("Moving basic attacks retain locomotion legs and a one-handed pass"),Animation->UsesUpperBody()
        &&Animation->CurrentAction()&&(Animation->CurrentAction()->GetName()==TEXT("Hooper_Attack")||Animation->CurrentAction()->GetName().Contains(TEXT("Wraparound_Pass"))));
    Animation->Prepare(2.04,500,180,LDBodyMotion::EAction::None,0,.12f,0,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("A released ball finishes its presentation after the authority cue ends"),Animation->CurrentAction()!=nullptr);
    Animation->Prepare(2.5,0,180,LDBodyMotion::EAction::Attack,.01f,.12f,2.5,nullptr,0,false,true);Evaluate();
    Animation->Prepare(2.52,0,180,LDBodyMotion::EAction::None,0,.12f,0,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("Cancelled windup cannot create a local throw"),Animation->CurrentAction()==nullptr);
    Animation->Prepare(3,500,180,LDBodyMotion::EAction::Cast,.2f,.3f,3,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("Moving skills use the moving two-hand gather shot over running legs"),Animation->UsesUpperBody()
        &&Animation->CurrentAction()&&Animation->CurrentAction()->GetName().Contains(TEXT("Pull_Up_Jump_Shot")));
    Animation->Prepare(4,0,180,LDBodyMotion::EAction::Cast,.2f,.3f,4,nullptr,0,false,true);Evaluate();
    TestTrue(TEXT("Standing skills use a standing shot, not a generic reach"),!Animation->UsesUpperBody()
        &&Animation->CurrentAction()&&(Animation->CurrentAction()->GetName()==TEXT("Hooper_Cast")||Animation->CurrentAction()->GetName().Contains(TEXT("Free_Throw"))||Animation->CurrentAction()->GetName().Contains(TEXT("Jump_Shot"))));
    Visual->SetHiddenInGame(true,false);Evaluate();
    TestTrue(TEXT("Hiding only the parent immediately hides the ball even after a pending pose evaluates"),Ball->bHiddenInGame);
    Visual->SetHiddenInGame(false,false);
    Animation->Prepare(5,0,180,LDBodyMotion::EAction::None,0,.3f,0,Body->Find(ELDArtAnim::Death)->Sequence,0,false,false);Evaluate();
    TestTrue(TEXT("Falling bodies do not retain a floating ball"),Ball->bHiddenInGame);
    Visual->SetCue(1,.06f,.12f,false,true);Visual->Animate(FVector(500,0,0),.016f);Evaluate();
    TestTrue(TEXT("The production cue/Animate bridge preserves the runtime graph and activates the one-hand attack"),
        Mesh->GetAnimInstance()==Animation&&Animation->UsesUpperBody()&&Animation->CurrentAction()
        &&(Animation->CurrentAction()->GetName()==TEXT("Hooper_Attack")||Animation->CurrentAction()->GetName().Contains(TEXT("Wraparound_Pass"))));
    Visual->SetCue(2,.2f,.3f,false,true);{FLDObservedCastView Line;Line.Delivery=uint8(ELDDemoTargetMode::DirectionLine)+1;Visual->SetCast(Line);}Visual->Animate(FVector(500,0,0),.016f);Evaluate();
    TestTrue(TEXT("The production skill cue reaches the moving basketball shot"),Animation->CurrentAction()
        &&Animation->CurrentAction()->GetName().Contains(TEXT("Pull_Up_Jump_Shot")));
    Visual->PlayFall();Visual->Animate(FVector::ZeroVector,.016f);Evaluate();
    TestTrue(TEXT("The production death bridge hides the basketball"),Ball->bHiddenInGame);
    TestTrue(TEXT("Animation never changes the gameplay owner transform"),Before.Equals(Owner->GetActorTransform()));

    const double FloorZ=Mesh->GetComponentLocation().Z;
    auto* Floor=World->SpawnActor<AStaticMeshActor>();
    Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
    Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetActorScale3D(FVector(10,10,1));
    Floor->SetActorLocation(FVector(0,0,FloorZ-50));
    const FName RightHand(TEXT("hand_r"));
    int32 FloorSamples=0, PalmSamples=0;
    double MaxPalmGap=0, SmallestLead=MAX_dbl, LowestBall=MAX_dbl;
    // Start the running clip on a known frame, then compare its live pose curve to the authored sequence.
    Animation->Prepare(7,0,Owner->GetActorRotation().Yaw,LDBodyMotion::EAction::None,0,.3f,0,nullptr,0,false,true);
    float MaxRunCurveError=0.f;
    for(int32 Frame=0;Frame<120;++Frame)
    {
        Animation->Prepare(7+Frame/60.,Motion->RunSpeedCmPerSec,Owner->GetActorRotation().Yaw,
            LDBodyMotion::EAction::None,0,.3f,0,nullptr,0,false,true);
        Evaluate();
        if(Frame<12){continue;}
        const UAnimSequence* RunClip=Motion->Run[0].Animation;
        const double ClipTime=FMath::Fmod(Frame/60.*1.3, double(RunClip->GetPlayLength()));
        const FName BallZ(TEXT("BallZ"));
        const float ExpectedZ=RunClip->EvaluateCurveData(BallZ,FAnimExtractContext(ClipTime,false));
        MaxRunCurveError=FMath::Max(MaxRunCurveError,FMath::Abs(Animation->GetCurveValue(BallZ)-ExpectedZ));
        const FVector Centre=Ball->GetComponentLocation();
        const double Height=Centre.Z-FloorZ;
        LowestBall=FMath::Min(LowestBall,Height);
        if(Animation->GetCurveValue(TEXT("BallContact"))>=.99f)
        {
            ++PalmSamples;
            const FVector PalmCentre=Mesh->GetSocketTransform(RightHand).TransformPosition(Motion->RightPalm);
            MaxPalmGap=FMath::Max(MaxPalmGap,FVector::Distance(Centre,PalmCentre));
        }
        if(Height<=Motion->BallRadiusCm+1)
        {
            ++FloorSamples;
            const FVector Original=Mesh->GetComponentTransform().TransformPosition(FVector(
                Animation->GetCurveValue(TEXT("BallX")),Animation->GetCurveValue(TEXT("BallY")),Animation->GetCurveValue(TEXT("BallZ"))));
            SmallestLead=FMath::Min(SmallestLead,FVector::DotProduct(Centre-Original,Owner->GetActorForwardVector()));
        }
    }
    AddInfo(FString::Printf(TEXT("RUN_DRIBBLE contacts=%d max_palm_gap_cm=%.2f bounces=%d forward_lead_cm=%.2f min_height_cm=%.2f"),
        PalmSamples,MaxPalmGap,FloorSamples,SmallestLead,LowestBall));
    TestTrue(TEXT("The live running pose advances at 1.3 times its authored cadence at reference speed"),MaxRunCurveError<.1f);
    TestTrue(TEXT("Contact samples keep the ball at the animated palm"),PalmSamples>10&&MaxPalmGap<8.);
    TestTrue(TEXT("The ball reaches the floor ahead of the old bounce position"),
        FloorSamples>1&&SmallestLead>8.&&LowestBall>=Motion->BallRadiusCm-.1);
    return true;
}
