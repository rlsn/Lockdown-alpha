#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "UI/LDMotion.h"
#include "UI/LDUIPaint.h"

class UOverlay;
class UTextBlock;
class UTexture2D;
class UWidgetTree;

// The combat HUD's answers to the own facts: which change of the read model just happened and when, and the small painted
// pieces that answer it. Presentation only, in local real seconds; nothing here is predicted, guessed or fed back.
namespace LDHudFx
{
    // One sample of the own facts as the HUD shows them (fractions of the maximum; negative = not known).
    struct FOwnSample
    {
        uint32 Match=0;
        uint32 Life=0;
        bool bAlive=false;
        float Health=-1.f;
        float Shield=0.f;
        float Momentum=-1.f;
        // The own body was struck in this sample (health or shield).
        bool bStruck=false;
        int32 Combo=0;
    };
    // What this sample set off, for the widgets' knocks.
    struct FOwnAnswer
    {
        bool bHit=false;
        bool bSpent=false;
        bool bRespawned=false;
    };
    // Turns consecutive samples into the instants the painters animate from (<0: never). The first sample of a life only
    // primes, so a respawn at full health is no heal; slow regeneration stays quiet.
    struct LOCKDOWN_API FOwnWatch
    {
        static constexpr float HealStep=.015f;
        static constexpr float SpendStep=.04f;
        static constexpr float GainStep=.03f;
        double HitAt=-1.,HealAt=-1.,ShieldAt=-1.,BreakAt=-1.,SpendAt=-1.,GainAt=-1.,ComboAt=-1.,RespawnAt=-1.;
        // Where the momentum bar stood before the last spend, and where the shield ended when it broke.
        float SpendFrom=0.f,BreakEnd=0.f;
        FOwnAnswer Observe(const FOwnSample& Now,double Seconds);
    private:
        FOwnSample Last;
        bool bPrimed=false,bWasDown=false;
    };
    // A shown figure that rolls to its value: whole numbers while it moves, the exact words once it is there.
    struct LOCKDOWN_API FFigure
    {
        double Value=0.;
        FString Exact;
        bool bKnown=false;
        LDMotion::FRoll Roll;
        void Set(double InValue,const FString& InExact){Value=InValue;Exact=InExact;bKnown=true;}
        void Unknown(const FString& InExact){bKnown=false;Exact=InExact;Roll.Reset();}
        FString Advance(double Now);
    private:
        bool bRested=false;
    };
    // One status icon of the bottom bar: when it came, when its stacks last rose, when it went, and where it stood.
    struct FStatusTile
    {
        double BornAt=0.,KnockAt=-1.,GoneAt=-1.;
        int32 Stacks=1;
        // From the row's bottom edge, which stays put while its height follows the icons.
        FBox2D Box=FBox2D(ForceInit);
        TWeakObjectPtr<UTexture2D> Picture;
        FString Glyph;
        FLinearColor Rim=FLinearColor::White;
    };
    inline constexpr double StatusLeaveSeconds=LDMotionTokens::Enter;

    // A short figure (a count, a score) that rolls over when it changes: the old one leaves as the new one comes in, upwards
    // for more and downwards for less. The first one seen stands at once.
    struct LOCKDOWN_API FRollingText
    {
        FString Text,Was;
        double At=-1.;
        bool bUp=true;
        // NotBefore holds a change back until its place is on screen.
        void Show(const FString& Next,double Now,double NotBefore=-1.);
        // 0 the old one stands, 1 the new one does.
        float Turn(double Now) const;
    };
    inline constexpr double RollOverSeconds=LDMotionTokens::Roll;
    LOCKDOWN_API void PaintRolling(const LDUIPaint::FContext& P,int32 Layer,const FRollingText& Figure,const FSlateFontInfo& Font,FVector2D At,
        const FLinearColor& Ink,FVector2D Align,double Now);
    // A text block whose changes roll over: the block keeps its words, size and ink, the face over it draws them.
    LOCKDOWN_API UOverlay* RollingFace(UWidgetTree* Tree,UTextBlock* Text);

    // Which way on the screen a blow came from, as Arc reads a start angle: 0 at the top, clockwise, in degrees.
    LOCKDOWN_API float BearingOf(FVector2D Body,FVector2D From);
    // The own body's hit arc: full at once, gone after HitArcSeconds.
    inline constexpr double HitArcSeconds=LDMotionTokens::Moment;
    LOCKDOWN_API void PaintHitArc(const LDUIPaint::FContext& P,int32 Layer,FVector2D Body,float Bearing,double Age);

    // 0, past 1 and back to 1: something landing in its place.
    LOCKDOWN_API float Arrive(double Age,double Duration=LDMotionTokens::Land);
    // From a size back to 1; 1 before it starts and after it ends.
    LOCKDOWN_API float Settle(double Age,float From,double Duration=LDMotionTokens::Land);
    // The opacity of something in its last two seconds: steady before them, blinking faster towards the end.
    LOCKDOWN_API float LastCall(double SecondsLeft);
    LOCKDOWN_API FBox2D Scaled(const FBox2D& Box,float Scale);
    // Six splinters flying from At and falling; nothing after Duration.
    LOCKDOWN_API void Shards(const LDUIPaint::FContext& P,int32 Layer,FVector2D At,const FLinearColor& Ink,double Age,double Duration=LDMotionTokens::Burst);
}
