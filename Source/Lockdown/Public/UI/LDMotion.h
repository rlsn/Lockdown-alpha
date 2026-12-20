#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "Components/SlateWrapperTypes.h"
#include "UI/LDHUDStyle.h"

class UWidget;

// Shared presentation motion of the interface: how a page, panel, row or card enters and leaves, and the short knocks
// (pop, shake) that answer an event. It moves render transform and opacity only, so layout and hit boxes never move, and it
// never delays input: a leaving widget takes no input from the first frame. A widget given to these calls leaves its render
// opacity, translation and scale to them while it moves. Anything never painted yet (no geometry) changes at once.
namespace LDMotion
{
    // Where an entering widget comes from; it leaves the same way at half the distance.
    enum class EFrom : uint8 { Nowhere, Above, Below, Left, Right, Small };
    struct FPresence
    {
        EFrom From=EFrom::Below;
        float Travel=16.f;
        double In=LDHUDStyle::MotionEnter;
        double Out=LDHUDStyle::MotionLeave;
        // Waits this long, invisible, before it enters (a row of a staggered list).
        double Delay=0.;
        ESlateVisibility Shown=ESlateVisibility::SelfHitTestInvisible;
    };
    // Shows or hides W with motion; calling it again with the same bShown changes nothing, so a refresh may call it freely.
    // While W leaves it is HitTestInvisible and IsShown is false; Collapsed once it is gone.
    LOCKDOWN_API void Present(UWidget* W,bool bShown,const FPresence& How=FPresence());
    // Whether W is shown and stays so: logic asks this instead of IsVisible, which is still true while W leaves.
    LOCKDOWN_API bool IsShown(const UWidget* W);
    LOCKDOWN_API bool IsLeaving(const UWidget* W);
    // Shows or hides W at once and ends its motion.
    LOCKDOWN_API void Snap(UWidget* W,bool bShown,ESlateVisibility Shown=ESlateVisibility::SelfHitTestInvisible);
    // Replays the entrance of a widget that is already shown (new content in the same place: a tab, a page).
    LOCKDOWN_API void Enter(UWidget* W,const FPresence& How=FPresence());
    // Enters each widget Step seconds after the one before it, the last one at most MaxDelay late.
    LOCKDOWN_API void Stagger(TConstArrayView<UWidget*> Row,double Step,const FPresence& How=FPresence(),double MaxDelay=.3);
    // A knock: W jumps to Scale and settles back, or swings sideways by Px.
    LOCKDOWN_API void Pop(UWidget* W,float Scale=LDMotionTokens::PopScale,double Duration=LDHUDStyle::MotionPulse);
    LOCKDOWN_API void Shake(UWidget* W,float Px=6.f,double Duration=LDHUDStyle::MotionPulse);

    // The sideways offset of a shake Age seconds after it started: three swings that die out.
    LOCKDOWN_API float ShakeOffset(double Age,double Duration,float Px);

    // A figure that rolls to its target instead of jumping; the first value is taken at once. bSnapDown keeps a loss instant.
    struct FRoll
    {
        double Shown=0.;
        double LastAt=-1.;
        double Advance(double Target,double Now,double Rate=13.,bool bSnapDown=false)
        {
            if(LastAt<0.||Now-LastAt>.5||(bSnapDown&&Target<Shown)){Shown=Target;LastAt=Now;return Shown;}
            Shown+=(Target-Shown)*(1.-FMath::Exp(-(Now-LastAt)*Rate));LastAt=Now;
            const double Close=FMath::Max(.0005,FMath::Abs(Target)*.002);
            if(FMath::Abs(Target-Shown)<=Close){Shown=Target;}
            return Shown;
        }
        bool IsMoving(double Target) const {return LastAt>=0.&&Shown!=Target;}
        void Reset(){*this=FRoll();}
    };
}
