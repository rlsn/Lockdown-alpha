#include "UI/LDMotion.h"
#include "Blueprint/UserWidget.h"
#include "Components/PanelWidget.h"
#include "Components/Widget.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/LDTween.h"

namespace
{
    struct FMotionEntry
    {
        LDMotion::FPresence How;
        // The presence (0 gone .. 1 settled) moves from FromK to 1, or to 0 while leaving.
        float FromK=1.f;
        double StartedAt=-1.;
        bool bLeaving=false;
        double PopAt=-1.,PopFor=0.;
        float PopScale=1.f;
        double ShakeAt=-1.,ShakeFor=0.;
        float ShakePx=0.f;

        float Presence(double Now) const
        {
            if(StartedAt<0.){return 1.f;}
            return bLeaving?FMath::Lerp(FromK,0.f,LDTween::Progress(Now-StartedAt,How.Out,LDTween::ECurve::EaseIn))
                :FMath::Lerp(FromK,1.f,LDTween::Progress(Now-StartedAt-How.Delay,How.In,LDTween::ECurve::EaseOut));
        }
        bool IsMoving(double Now) const
        {
            return (StartedAt>=0.&&Now-StartedAt<(bLeaving?How.Out:How.Delay+How.In))||(PopAt>=0.&&Now-PopAt<PopFor)||(ShakeAt>=0.&&Now-ShakeAt<ShakeFor);
        }
    };
    TMap<TWeakObjectPtr<UWidget>,FMotionEntry>& MotionEntries(){static TMap<TWeakObjectPtr<UWidget>,FMotionEntry> Entries;return Entries;}
    FTSTicker::FDelegateHandle MotionTicker;

    // Only something that has been on screen can move; a widget built this frame, or one in a test without a window, has no
    // painted ancestor and changes at once.
    bool MotionCanPlay(const UWidget* W)
    {
        if(!W||!FSlateApplication::IsInitialized()||!W->GetCachedWidget().IsValid()){return false;}
        for(const UWidget* At=W;At;)
        {
            const FVector2D Size(At->GetCachedGeometry().GetLocalSize());
            if(Size.X>0.&&Size.Y>0.){return true;}
            const UWidget* Parent=At->GetParent();
            At=Parent?Parent:At->GetTypedOuter<UUserWidget>();
        }
        return false;
    }
    void MotionApply(UWidget* W,const FMotionEntry& Entry,double Now)
    {
        const float K=Entry.Presence(Now);
        const float Travel=Entry.How.Travel*(Entry.bLeaving?.5f:1.f)*(1.f-K);
        FVector2D Offset=FVector2D::ZeroVector;
        float Scale=1.f;
        switch(Entry.How.From)
        {
        case LDMotion::EFrom::Above: Offset.Y=-Travel;break;
        case LDMotion::EFrom::Below: Offset.Y=Travel;break;
        case LDMotion::EFrom::Left: Offset.X=-Travel;break;
        case LDMotion::EFrom::Right: Offset.X=Travel;break;
        case LDMotion::EFrom::Small: Scale=FMath::Lerp(.95f,1.f,K);break;
        default: break;
        }
        if(Entry.PopAt>=0.){Scale*=FMath::Lerp(Entry.PopScale,1.f,LDTween::Progress(Now-Entry.PopAt,Entry.PopFor,LDTween::ECurve::EaseOut));}
        if(Entry.ShakeAt>=0.){Offset.X+=LDMotion::ShakeOffset(Now-Entry.ShakeAt,Entry.ShakeFor,Entry.ShakePx);}
        LDTween::SetOpacity(W,K);LDTween::SetTranslation(W,Offset);LDTween::SetScale(W,Scale);
    }
    // The end of a motion: at rest, or gone. A visibility someone else has set since is left alone.
    void MotionSettle(UWidget* W,const FMotionEntry& Entry)
    {
        if(Entry.bLeaving&&W->GetVisibility()==ESlateVisibility::HitTestInvisible){W->SetVisibility(ESlateVisibility::Collapsed);}
        LDTween::SetOpacity(W,1.f);LDTween::SetTranslation(W,FVector2D::ZeroVector);LDTween::SetScale(W,1.f);
    }
    bool MotionTick(float)
    {
        const double Now=FPlatformTime::Seconds();
        // Copied keys: settling a widget may start or end another motion.
        TArray<TWeakObjectPtr<UWidget>> Keys;MotionEntries().GetKeys(Keys);
        for(const TWeakObjectPtr<UWidget>& Key:Keys)
        {
            const FMotionEntry* Found=MotionEntries().Find(Key);
            if(!Found){continue;}
            UWidget* W=Key.Get();
            if(!W){MotionEntries().Remove(Key);continue;}
            const FMotionEntry Entry=*Found;
            if(Entry.IsMoving(Now)){MotionApply(W,Entry,Now);continue;}
            MotionEntries().Remove(Key);
            MotionSettle(W,Entry);
        }
        if(!MotionEntries().IsEmpty()){return true;}
        MotionTicker.Reset();return false;
    }
    FMotionEntry& MotionStart(UWidget* W)
    {
        if(!MotionTicker.IsValid()){MotionTicker=FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&MotionTick));}
        return MotionEntries().FindOrAdd(W);
    }
    bool MotionIsOn(const UWidget* W)
    {
        const ESlateVisibility Now=W->GetVisibility();
        return Now!=ESlateVisibility::Collapsed&&Now!=ESlateVisibility::Hidden;
    }
    const FMotionEntry* MotionFind(const UWidget* W){return W?MotionEntries().Find(const_cast<UWidget*>(W)):nullptr;}
}

bool LDMotion::IsLeaving(const UWidget* W)
{
    const FMotionEntry* Entry=MotionFind(W);
    return Entry&&Entry->bLeaving&&W->GetVisibility()==ESlateVisibility::HitTestInvisible;
}
bool LDMotion::IsShown(const UWidget* W){return W&&MotionIsOn(W)&&!IsLeaving(W);}
void LDMotion::Snap(UWidget* W,bool bShown,ESlateVisibility Shown)
{
    if(!W){return;}
    if(MotionFind(W))
    {
        MotionEntries().Remove(W);
        LDTween::SetOpacity(W,1.f);LDTween::SetTranslation(W,FVector2D::ZeroVector);LDTween::SetScale(W,1.f);
    }
    const ESlateVisibility Wanted=bShown?Shown:ESlateVisibility::Collapsed;
    if(W->GetVisibility()!=Wanted){W->SetVisibility(Wanted);}
}
void LDMotion::Present(UWidget* W,bool bShown,const FPresence& How)
{
    if(!W){return;}
    const bool bWas=IsShown(W);
    if(bWas==bShown)
    {
        // Settled either way: a shown widget may still change how it takes input.
        if(bShown&&W->GetVisibility()!=How.Shown){W->SetVisibility(How.Shown);}
        return;
    }
    if(!MotionCanPlay(W)){Snap(W,bShown,How.Shown);return;}
    const double Now=FPlatformTime::Seconds();
    FMotionEntry& Entry=MotionStart(W);
    // Turning round mid-way starts from where it is; otherwise an entrance starts from nothing and an exit from rest.
    const float From=Entry.StartedAt>=0.?Entry.Presence(Now):bShown?0.f:1.f;
    Entry.How=How;Entry.FromK=From;Entry.StartedAt=Now;Entry.bLeaving=!bShown;
    if(From>0.f){Entry.How.Delay=0.;}
    W->SetVisibility(bShown?How.Shown:ESlateVisibility::HitTestInvisible);
    MotionApply(W,Entry,Now);
}
void LDMotion::Enter(UWidget* W,const FPresence& How)
{
    if(!W||!IsShown(W)||!MotionCanPlay(W)){return;}
    const double Now=FPlatformTime::Seconds();
    FMotionEntry& Entry=MotionStart(W);
    Entry.How=How;Entry.FromK=0.f;Entry.StartedAt=Now;Entry.bLeaving=false;
    MotionApply(W,Entry,Now);
}
void LDMotion::Stagger(TConstArrayView<UWidget*> Row,double Step,const FPresence& How,double MaxDelay)
{
    int32 Place=0;
    for(UWidget* W:Row)
    {
        if(!W){continue;}
        FPresence One=How;One.Delay+=FMath::Min(MaxDelay,Step*Place++);
        Enter(W,One);
    }
}
void LDMotion::Pop(UWidget* W,float Scale,double Duration)
{
    if(!IsShown(W)||!MotionCanPlay(W)){return;}
    FMotionEntry& Entry=MotionStart(W);
    Entry.PopAt=FPlatformTime::Seconds();Entry.PopFor=Duration;Entry.PopScale=Scale;
}
void LDMotion::Shake(UWidget* W,float Px,double Duration)
{
    if(!IsShown(W)||!MotionCanPlay(W)){return;}
    FMotionEntry& Entry=MotionStart(W);
    Entry.ShakeAt=FPlatformTime::Seconds();Entry.ShakeFor=Duration;Entry.ShakePx=Px;
}
float LDMotion::ShakeOffset(double Age,double Duration,float Px)
{
    if(Age<0.||Duration<=0.||Age>=Duration){return 0.f;}
    const double T=Age/Duration;
    return Px*float(FMath::Sin(T*3.*UE_DOUBLE_TWO_PI)*(1.-T));
}
