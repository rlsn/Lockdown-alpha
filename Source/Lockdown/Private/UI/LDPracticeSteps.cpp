#include "UI/LDPracticeSteps.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDPracticeRoom.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDModel.h"
#include "UI/LDRecipeView.h"
#include "UI/LDTerms.h"
#include "UI/LDTween.h"

LDPracticeSteps::FFacts LDPracticeSteps::Read(const FLDCombatOwnerView* Combat,const FLDProgressionView* Progression,
    const FLDDemoContentDefinitions* Content,const FLDPracticeCourseRow* Course)
{
    static_assert(UE_ARRAY_COUNT(LDTerms::PracticeSteps)==Count);
    FFacts Out(InPlace,false);
    Out[0]=Combat&&Combat->Cues.ReleasedAtMs>0&&!Combat->Cues.bReleasedBasic&&!Combat->Cues.CastDefinitionId.IsNone();
    if(Progression&&Progression->bValid)
    {
        Out[1]=Progression->Cards.ContainsByPredicate([](const FLDCardInstanceView& Card){return Card.Target.Kind!=ELDCardTargetKind::None;});
        if(Content&&Out[1])
        {
            Out[2]=!LDRecipeView::OnBody(*Content,*Progression,{}).IsEmpty();
            for(const FLDActiveSlotView& Active:Progression->Actives)
            {
                const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Active.DefinitionId);
                if(!Crafted){continue;}
                Out[2]=Out[2]||!LDRecipeView::OnSkill(*Content,Crafted->Target.Mode,LDHUD::InstalledBuildCards(*Progression,Active.DefinitionId,Content),
                    LDHUD::InstalledBuildElements(*Progression,Active.DefinitionId,Content),{}).IsEmpty();
            }
        }
    }
    Out[3]=Course&&Course->Sprays>0;
    Out[4]=Course&&Course->Deliveries>0;
    return Out;
}

bool LDPracticeSteps::FTracker::Observe(const FFacts& Facts,double Now)
{
    bool bTicked=false;
    for(int32 Step=0;Step<Count;++Step)
    {
        if(Facts[Step]&&DoneAt[Step]<0.){DoneAt[Step]=FMath::Max(0.,Now);bTicked=true;}
    }
    return bTicked;
}

int32 LDPracticeSteps::FTracker::Next() const
{
    for(int32 Step=0;Step<Count;++Step){if(!IsDone(Step)){return Step;}}
    return INDEX_NONE;
}

void LDPracticeSteps::Paint(const LDUIPaint::FContext& P,const FTracker& Steps,double Now)
{
    const FLinearColor Quiet(FColor(0x7D,0x83,0x8C)),Rim(FColor(0x5C,0x61,0x6A));
    const FBox2D Card(FVector2D::ZeroVector,CardSize);
    P.Shape(P.Layer,LDUIPaint::EShape::Rounded,Card,6.f,LDUIPaint::FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.86f)));
    P.Edge(P.Layer+1,LDUIPaint::EShape::Rounded,Card,6.f,LDBroadcast::White.CopyWithNewOpacity(.14f),1.f);
    LDBroadcastPaint::Text(P,P.Layer+2,LDTerms::PracticeField,LDBroadcastPaint::LabelFont(24.f,true),FVector2D(18.,28.),LDBroadcast::White,FVector2D(0.,.5));
    const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(20.f,false);
    const int32 Open=Steps.Next();
    for(int32 Step=0;Step<Count;++Step)
    {
        const FVector2D At(12.,56.+Step*49.);
        const FBox2D Row(At,At+FVector2D(306.,42.));
        const bool bDone=Steps.IsDone(Step),bNext=Step==Open;
        if(bNext)
        {
            LDBroadcastPaint::Block(P,P.Layer+2,Row,LDBroadcast::White.CopyWithNewOpacity(.08f));
            LDBroadcastPaint::Block(P,P.Layer+3,FBox2D(Row.Min,FVector2D(Row.Min.X+3.,Row.Max.Y)),LDBroadcast::White);
        }
        const double Age=bDone?Now-Steps.DoneAt[Step]:-1.;
        if(bDone&&Age<.5)
        {
            const float Left=1.f-LDTween::Progress(Age,.5,LDTween::ECurve::EaseOut);
            P.Shape(P.Layer+2,LDUIPaint::EShape::Rounded,Row,4.f,LDUIPaint::FFill::Linear(90.f,{{0.f,LDBroadcast::Orange.CopyWithNewOpacity(.5f)},
                {1.f,LDBroadcast::Orange.CopyWithNewOpacity(0.f)}}),Left);
        }
        // The tick lands from above its size.
        const double Scale=bDone?FMath::Lerp(2.2,1.,double(LDTween::Progress(Age,.22,LDTween::ECurve::EaseOut))):1.;
        const FVector2D Centre=At+FVector2D(21.,21.);
        const FBox2D Box(Centre-FVector2D(13.,13.)*Scale,Centre+FVector2D(13.,13.)*Scale);
        if(bDone)
        {
            P.Shape(P.Layer+4,LDUIPaint::EShape::Rounded,Box,4.f,LDUIPaint::FFill::Solid(LDBroadcast::Orange));
            P.Stroke(P.Layer+5,{Centre+FVector2D(-7.,0.)*Scale,Centre+FVector2D(-2.,6.)*Scale,Centre+FVector2D(7.,-6.)*Scale},LDBroadcast::Ink,float(3.5*Scale));
        }
        else{P.Edge(P.Layer+4,LDUIPaint::EShape::Rounded,Box,4.f,bNext?LDBroadcast::White:Rim,2.f);}
        LDBroadcastPaint::Text(P,P.Layer+4,LDTerms::PracticeSteps[Step],Font,FVector2D(At.X+46.,At.Y+21.),
            bDone?LDBroadcast::Grey:bNext?LDBroadcast::White:Quiet,FVector2D(0.,.5));
    }
}
