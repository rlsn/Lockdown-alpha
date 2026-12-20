#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Character/LDBasketballMotion.h"
#include "LDBasketballAnimInstance.generated.h"

class UStaticMeshComponent;

// One local presentation graph for the owned body and authorized proxies alike. There is no game-rule state here.
UCLASS(Transient)
class LOCKDOWN_API ULDBasketballAnimInstance : public UAnimInstance
{
    GENERATED_BODY()
public:
    void Bind(ULDBasketballMotionSet* InMotion, UStaticMeshComponent* InBall, const FVector& InMeshForward);
    void Prepare(double Clock, float Speed, float FacingYaw, LDBodyMotion::EAction Action, float Age,
        float ImpactSeconds, double ActionIdentity, UAnimSequence* Override, float OverrideTime, bool bDash, bool bShowBall);
    // The motion family of the next attack or cast (LDActionMotion): the shown basic's combo step and the cast's delivery.
    void SetActionStyle(uint8 InComboStep, uint8 InDelivery) { StyleStep = InComboStep; StyleDelivery = InDelivery; }
    // The local player's held skill aim: with no action, the upper body eases into the spell-ready loop.
    void SetAimHold(bool bHold, uint8 InAimDelivery = 0) { bAimHold = bHold; if (bHold) { AimDelivery = InAimDelivery; } }
    // Presentation stills (lobby seat portraits, DEV captures): hold one clip of the motion set at one time, the ball
    // following the hand as in play unless bHideBall (a clip without a ball). A null clip returns to the live graph.
    void HoldPose(UAnimSequence* Clip, float Time, bool bHideBall = false) { HeldSequence = Clip; HeldTime = Time; bHeldHideBall = bHideBall; }
    const UAnimSequence* CurrentAction() const { return ActionSequence; }
    float CurrentActionTime() const { return ActionTime; }
    bool UsesUpperBody() const { return UpperWeight > 0; }
    uint32 TurnCount() const { return Turns; }
    virtual void NativeUninitializeAnimation() override;
protected:
    virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
    virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
private:
    friend struct FLDBasketballAnimProxy;
    void UpdateBallFromFinalPose();
    UPROPERTY(Transient) TObjectPtr<ULDBasketballMotionSet> Motion;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Ball;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> BaseSequence;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> PreviousSequence;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> ActionSequence;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> HeldSequence;
    // Skill motions of their own (LDActionMotion::OwnMotionOf), loaded once by clip name.
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UAnimSequence>> OwnClips;
    UAnimSequence* OwnClipOf(const TCHAR* Clip);
public:
#if WITH_DEV_AUTOMATION_TESTS
    // DEV review captures: every local-only (Fab, Mixamo) skill motion reads as absent, so the tracked fallback motions show.
    static inline bool bDevSkipLocalOnlyClips=false;
#endif
private:
    float HeldTime=0;
    bool bHeldHideBall=false;
    float BaseTime=0,PreviousTime=0,BaseBlend=1,ActionTime=0,FullWeight=0,UpperWeight=0,ArmWeight=0;
    double LastClock=-1,LastActionIdentity=-1,TurnAt=-1,NextTurnAt=0;
    LDBodyMotion::EAction LastAction=LDBodyMotion::EAction::None;
    FLDBasketballActionClip Active;
    float IdleAge=0,LastFacing=0,TurnDuration=0,ActionWeight=0,AimWeight=0,AimTime=0;
    bool bAimHold=false;
    uint8 AimDelivery=0;
    float CurrentAge=0,CurrentImpact=0,CurrentDuration=0;
    float RunBounceHeight=0,RunDribbleWeight=0;
    bool bHasFacing=false,bLeft=false,bBallVisible=false,bThrowing=false,bWasReleased=false,bNormalizeTurn=false;
    // The action reached its release (its age past the impact). Apart from the ball leaving the hand (bWasReleased, set only while
    // the ball shows), so a skill clip without a ball still plays its follow-through after the authority cue ends.
    bool bActionReleased=false;
public:
    // The aim stance's blend-in time and its weight on the upper body.
    static constexpr float AimBlendSeconds=.06f;
    static constexpr float AimUpperWeight=.88f;
    bool ActionReleased() const { return bActionReleased; }
    float AimStanceWeight() const { return AimWeight; }
private:
    FVector MeshForward=FVector::ForwardVector;
    FVector ReleasePoint=FVector::ZeroVector,ReleaseForward=FVector::ForwardVector;
    FDelegateHandle BallPoseHandle;
    uint32 Variation=0,Turns=0;
    uint8 StyleStep=0,StyleDelivery=0;
};
