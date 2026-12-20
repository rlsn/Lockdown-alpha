#include "UI/LDHudBeats.h"
#include "Algo/StableSort.h"
#include "Combat/LDCombatSourceRules.h"
#include "Framework/LDCaptureTypes.h"
#include "Rendering/DrawElements.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUDFx.h"
#include "UI/LDTween.h"
#include "UI/LDUIInks.h"

namespace
{
    float BeatsEaseInOut(float T)
    {
        T=FMath::Clamp(T,0.f,1.f);
        return T<.5f?4.f*T*T*T:1.f-FMath::Pow(-2.f*T+2.f,3.f)*.5f;
    }
}

LDHudBeats::FClip::FClip(const LDUIPaint::FContext& P,const FBox2D& Box):Elements(P.Elements)
{
    const FVector2D A=P.Geometry.LocalToAbsolute(Box.Min),B=P.Geometry.LocalToAbsolute(Box.Max);
    Elements.PushClip(FSlateClippingZone(FSlateRect(float(FMath::Min(A.X,B.X)),float(FMath::Min(A.Y,B.Y)),float(FMath::Max(A.X,B.X)),float(FMath::Max(A.Y,B.Y)))));
}
LDHudBeats::FClip::~FClip(){Elements.PopClip();}

// ---- 01 ----
TArray<LDHudBeats::FSeatScore> LDHudBeats::RankSeats(TConstArrayView<FSeatScore> Seats)
{
    TArray<FSeatScore> Out(Seats.GetData(),Seats.Num());
    Algo::StableSort(Out,[](const FSeatScore& A,const FSeatScore& B){return A.Score!=B.Score?A.Score>B.Score:A.Seat<B.Seat;});
    return Out;
}
int32 LDHudBeats::LeaderOf(TConstArrayView<FSeatScore> Ranked)
{
    if(Ranked.IsEmpty()||Ranked[0].Score<=0){return INDEX_NONE;}
    return Ranked.Num()>1&&Ranked[1].Score==Ranked[0].Score?INDEX_NONE:Ranked[0].Seat;
}
float LDHudBeats::SwapShare(double Age)
{
    if(Age<SwapDelay){return 0.f;}
    return BeatsEaseInOut(float((Age-SwapDelay)/SwapSeconds));
}
void LDHudBeats::FScoreRace::Observe(uint32 Match,TConstArrayView<FSeatScore> Ranked,double Now)
{
    if(Match!=SeenMatch){Reset();SeenMatch=Match;}
    const bool bPrime=!bPrimed;
    for(int32 Place=0;Place<Ranked.Num();++Place)
    {
        const FSeatScore& Seat=Ranked[Place];
        FRow* Known=Rows.Find(Seat.Seat);
        if(!Known||bPrime)
        {
            FRow& Row=Rows.Add(Seat.Seat);Row.Score=Seat.Score;Row.Place=Place;Row.FromPlace=Place;
            continue;
        }
        if(Seat.Score!=Known->Score)
        {
            Known->Was=FString::FromInt(Known->Score);Known->Score=Seat.Score;Known->ScoreAt=Now;
        }
        if(Place!=Known->Place)
        {
            // Mid-glide the row starts again from where it is shown.
            Known->FromPlace=Known->Place;Known->bRose=Place<Known->Place;Known->Place=Place;Known->MovedAt=Now;
        }
    }
    const int32 Next=LeaderOf(Ranked);
    if(bPrime){Leader=Next;OldLeader=INDEX_NONE;LeaderAt=-1.;}
    else if(Next!=Leader){OldLeader=Leader;Leader=Next;LeaderAt=Now;}
    bPrimed=true;
}
float LDHudBeats::FScoreRace::PlaceOf(int32 Seat,double Now) const
{
    const FRow* Row=Rows.Find(Seat);
    if(!Row){return 0.f;}
    if(Row->MovedAt<0.){return float(Row->Place);}
    return FMath::Lerp(float(Row->FromPlace),float(Row->Place),SwapShare(Now-Row->MovedAt));
}
float LDHudBeats::FScoreRace::LiftOf(int32 Seat,double Now) const
{
    const FRow* Row=Rows.Find(Seat);
    if(!Row||Row->MovedAt<0.){return 0.f;}
    const double Age=Now-Row->MovedAt;
    const float U=SwapShare(Age);
    if(U<=0.f||Age>SwapDelay+SwapSeconds+.2){return 0.f;}
    float Lift=float(FMath::Sin(UE_DOUBLE_PI*double(U)));
    Lift*=Row->bRose?-SwapLift:SwapSink;
    // The riser lands with a small rebound.
    const double Landed=Age-(SwapDelay+SwapSeconds);
    if(Row->bRose&&Landed>0.&&Landed<.18){Lift-=3.f*float(FMath::Sin(UE_DOUBLE_PI*Landed/.18)*(1.-Landed/.18));}
    return Lift;
}
float LDHudBeats::FScoreRace::DimOf(int32 Seat,double Now) const
{
    const FRow* Row=Rows.Find(Seat);
    if(!Row||Row->MovedAt<0.||Row->bRose){return 1.f;}
    return 1.f-SwapDim*float(FMath::Sin(UE_DOUBLE_PI*double(SwapShare(Now-Row->MovedAt))));
}

// ---- 02 ----
LDHudBeats::EEmblemChange LDHudBeats::FEmblemWatch::Observe(uint32 Match,uint64 Serial,const FGuid& Carrier,const FGuid& Self,double Now)
{
    if(Match!=SeenMatch){*this=FEmblemWatch();SeenMatch=Match;}
    EEmblemChange Out=EEmblemChange::None;
    const auto Play=[&](EEmblemChange What,const FGuid& Before,bool bCut)
    {
        Out=What;Change=What;From=Before;To=Carrier;At=Now;bFromDrop=bCut;
        bOwnLoss=Self.IsValid()&&Before==Self;
    };
    if(bSeen&&Serial!=0&&Serial==SeenSerial&&Carrier!=SeenCarrier)
    {
        if(!Carrier.IsValid()){Play(EEmblemChange::Drop,SeenCarrier,false);}
        else if(!SeenCarrier.IsValid()&&IsPending(Now)){Play(EEmblemChange::Steal,From,true);}
        else{Play(SeenCarrier.IsValid()?EEmblemChange::Steal:EEmblemChange::Pickup,SeenCarrier,false);}
    }
    SeenSerial=Serial;SeenCarrier=Carrier;bSeen=true;
    return Out;
}
void LDHudBeats::PaintPlateBreak(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Plate,const FLinearColor& Ink,double Age)
{
    if(Age<0.||Age>=HandoffSeconds){return;}
    const FVector2D C=Plate.GetCenter(),Half=Plate.GetExtent();
    // 0..CrackSeconds: it shakes, greys and two forked cracks run across it.
    if(Age<HandoffCrackSeconds)
    {
        const float K=float(Age/HandoffCrackSeconds);
        const FVector2D Shake(2.*FMath::Sin(Age*90.),0.);
        const FBox2D Box(Plate.Min+Shake,Plate.Max+Shake);
        LDBroadcastPaint::FillSlab(P,Layer,Box,FMath::Lerp(Ink,LDBroadcast::Grey,K));
        const FVector2D Top(C.X+Shake.X+Half.X*.1,Plate.Min.Y),Bottom(C.X+Shake.X-Half.X*.15,Plate.Max.Y),Mid(C.X+Shake.X+Half.X*.2,C.Y);
        P.Stroke(Layer+1,{Top,FMath::Lerp(Top,Mid,double(FMath::Min(1.f,K*2.f)))},LDBroadcast::White,2.f);
        if(K>.5f){P.Stroke(Layer+1,{Mid,FMath::Lerp(Mid,Bottom,double(K*2.f-1.f))},LDBroadcast::White,2.f);}
        if(K>.4f){P.Stroke(Layer+1,{Mid,Mid+FVector2D(Half.X*.7,-Half.Y*.5)*double(K)},LDBroadcast::White.CopyWithNewOpacity(.8f),1.5f);}
        if(K>.6f){P.Stroke(Layer+1,{Mid,Mid+FVector2D(-Half.X*.6,Half.Y*.6)*double(K)},LDBroadcast::White.CopyWithNewOpacity(.8f),1.5f);}
        return;
    }
    // Then the two halves turn away from the crack, fall HandoffDropPx under their weight and fade; splinters leave.
    const float T=float((Age-HandoffCrackSeconds)/(HandoffSeconds-HandoffCrackSeconds));
    const float Fall=HandoffDropPx*T*T*1.6f,Fade=1.f-T;
    for(int32 Side=0;Side<2;++Side)
    {
        const double Way=Side?1.:-1.,Spin=Way*.35*double(T);
        const FVector2D Pivot(C.X+Way*Half.X*.5,C.Y);
        TArray<FVector2D> Piece=Side
            ?TArray<FVector2D>{FVector2D(C.X+Half.X*.1,Plate.Min.Y),FVector2D(Plate.Max.X,Plate.Min.Y),FVector2D(Plate.Max.X-Half.Y*.4,Plate.Max.Y),FVector2D(C.X-Half.X*.15,Plate.Max.Y)}
            :TArray<FVector2D>{FVector2D(Plate.Min.X+Half.Y*.4,Plate.Min.Y),FVector2D(C.X+Half.X*.1,Plate.Min.Y),FVector2D(C.X-Half.X*.15,Plate.Max.Y),FVector2D(Plate.Min.X,Plate.Max.Y)};
        for(FVector2D& Point:Piece)
        {
            const FVector2D D=Point-Pivot;
            Point=Pivot+FVector2D(D.X*FMath::Cos(Spin)-D.Y*FMath::Sin(Spin),D.X*FMath::Sin(Spin)+D.Y*FMath::Cos(Spin))+FVector2D(Way*10.*double(T),double(Fall));
        }
        P.Polygon(Layer,Piece,LDUIPaint::FFill::Solid(LDBroadcast::Grey.CopyWithNewOpacity(Fade)));
    }
    LDHudFx::Shards(P,Layer+1,C,Ink,Age-HandoffCrackSeconds,.42);
    LDHudFx::Shards(P,Layer+1,C+FVector2D(4.,6.),LDBroadcast::Gold,Age-HandoffCrackSeconds-.03,.4);
    LDFx::Burst(P,Layer+1,Plate,LDBroadcast::Gold,Age-HandoffCrackSeconds,1.6f,.4,2.5f,true);
}

// ---- 03 ----
int32 LDHudBeats::MotesFor(int64 XP,bool bBig)
{
    return XP<=0?0:bBig?CampMotesBig:CampMotes;
}
double LDHudBeats::MoteLandAt(int32 Index)
{
    return double(Index)*MoteStagger+MoteRiseSeconds+MoteFlySeconds;
}
bool LDHudBeats::MoteAt(int32 Index,int32 Count,double Age,FVector2D From,FVector2D To,FVector2D& Out)
{
    const double Own=Age-double(Index)*MoteStagger;
    if(Own<0.||Own>=MoteRiseSeconds+MoteFlySeconds){return false;}
    // Spread round the source, then up, then an accelerating arc home.
    const double Angle=double(Index)/double(FMath::Max(1,Count))*UE_DOUBLE_TWO_PI;
    const FVector2D Spread(FMath::Cos(Angle)*18.,FMath::Sin(Angle)*8.);
    if(Own<MoteRiseSeconds)
    {
        const float R=LDTween::Progress(Own,MoteRiseSeconds,LDTween::ECurve::EaseOut);
        Out=From+Spread*double(R)-FVector2D(0.,double(MoteRisePx*R));
        return true;
    }
    const float T=float((Own-MoteRiseSeconds)/MoteFlySeconds);
    const float Side=(Index%2?1.f:-1.f)*(40.f+float(Index%5)*9.f);
    Out=LDFx::Flight(From+Spread-FVector2D(0.,MoteRisePx),To,T*T,140.f,Side);
    return true;
}
double LDHudBeats::CampRewardSeconds(int32 Count)
{
    return MoteLandAt(FMath::Max(0,Count-1))+.4;
}

// ---- 04 ----
void LDHudBeats::FFreezeWatch::Observe(bool bShown,bool bInFrozen,double Now)
{
    if(!bShown){bSeen=false;bFrozen=false;return;}
    if(bSeen&&bInFrozen!=bFrozen){if(bInFrozen){FrozenAt=Now;}else{ThawAt=Now;}}
    // A row that comes up already frozen shows the ice at once.
    if(!bSeen&&bInFrozen){FrozenAt=Now-1.;}
    bFrozen=bInFrozen;bSeen=true;
}
float LDHudBeats::CrackShare(double SinceFrozen)
{
    return SinceFrozen<0.?0.f:SinceFrozen<.1?.4f:SinceFrozen<.2?.7f:1.f;
}
float LDHudBeats::KeptFloor(TConstArrayView<float> Floors,float Progress)
{
    float Kept=0.f;
    for(const float Floor:Floors){if(Floor<=Progress+1e-4f){Kept=FMath::Max(Kept,Floor);}}
    return Kept;
}
void LDHudBeats::PaintIce(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Track,float Crack,double Now,float Alpha)
{
    if(Alpha<=0.f){return;}
    const LDUIPaint::FContext Ice=P.WithOpacity(Alpha);
    const FBox2D Shell=LDUIPaint::Grow(Track,2.f);
    Ice.Shape(Layer,LDUIPaint::EShape::Rounded,Shell,0.f,LDUIPaint::FFill::Linear(90.f,
        {{0,LDBroadcast::Chill.CopyWithNewOpacity(.55f)},{.5f,LDBroadcast::FrostWords.CopyWithNewOpacity(.35f)},{1,LDBroadcast::Chill.CopyWithNewOpacity(.6f)}}));
    // Cracks from the front back towards the start, grown to Crack.
    const double W=Shell.GetSize().X,H=Shell.GetSize().Y;
    TArray<FVector2D> Run;
    constexpr int32 Steps=9;
    const int32 Shown=FMath::Max(1,FMath::RoundToInt(float(Steps)*FMath::Clamp(Crack,0.f,1.f)));
    for(int32 Step=0;Step<=Shown;++Step)
    {
        const double X=Shell.Max.X-W*double(Step)/double(Steps);
        Run.Add(FVector2D(X,Shell.Min.Y+H*(Step%2?.25:.75)));
    }
    Ice.Stroke(Layer+1,Run,LDBroadcast::White.CopyWithNewOpacity(.85f),1.2f);
    if(Crack>.6f){Ice.Stroke(Layer+1,{Run[FMath::Min(2,Run.Num()-1)],Run[FMath::Min(2,Run.Num()-1)]+FVector2D(-10.,-H*.4)},LDBroadcast::White.CopyWithNewOpacity(.7f),1.f);}
    // Frost on the front edge and small glints that come and go.
    Ice.Line(Layer+1,FVector2D(Shell.Max.X,Shell.Min.Y),FVector2D(Shell.Max.X,Shell.Max.Y),LDBroadcast::White,2.f);
    for(int32 Glint=0;Glint<9;++Glint)
    {
        const double GX=Shell.Min.X+W*FMath::Fmod(double(Glint)*.137+.05,1.),GY=Shell.Min.Y+H*double((Glint*5)%9)/9.;
        const float A=.8f*(.6f+.4f*float(FMath::Sin(Now*3.+double(Glint))));
        const double S=1.5+double(Glint%3);
        Ice.Polygon(Layer+2,{FVector2D(GX,GY-S),FVector2D(GX+S*.6,GY),FVector2D(GX,GY+S),FVector2D(GX-S*.6,GY)},LDUIPaint::FFill::Solid(LDBroadcast::White.CopyWithNewOpacity(A)));
    }
}
void LDHudBeats::PaintThaw(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Track,double Age)
{
    if(Age<0.||Age>=ThawSeconds){return;}
    const double W=Track.GetSize().X,Y=Track.GetCenter().Y;
    for(int32 Spot=0;Spot<4;++Spot)
    {
        const FVector2D At(Track.Min.X+W*(.15+.27*double(Spot)),Y);
        LDHudFx::Shards(P,Layer,At,Spot%2?LDBroadcast::White:LDBroadcast::Chill,Age-.02*Spot,.42);
    }
    LDFx::Burst(P,Layer,LDUIPaint::Grow(Track,2.f),LDBroadcast::Chill,Age,1.3f,.4,3.f);
    LDFx::Sheen(P,Layer+1,Track,Age,LDBroadcast::White.CopyWithNewOpacity(.85f),.4,true);
    LDFx::Cut(P,Layer+1,Track,1.f,Age,.28);
}

// ---- 05 ----
float LDHudBeats::StampScale(double Age)
{
    if(Age<0.||Age>=StampSeconds){return 1.f;}
    return 1.f+(StampFrom-1.f)*(1.f-LDTween::Ease(LDTween::ECurve::Back,float(Age/StampSeconds)));
}
float LDHudBeats::BracketGap(double Age)
{
    return FMath::Lerp(18.f,5.f,LDTween::Progress(Age,.22,LDTween::ECurve::EaseOut));
}
float LDHudBeats::LoserDrop(double Age)
{
    return LoserDropPx*LDTween::Progress(Age-LoserCutSeconds,LoserDropSeconds,LDTween::ECurve::EaseIn);
}

// ---- 07 ----
void LDHudBeats::FClockFlip::Show(const FString& Next,double Now)
{
    if(Next.Equals(Text,ESearchCase::CaseSensitive)){return;}
    Was=Text;Text=Next;At=Was.IsEmpty()?-1.:Now;
}
int32 LDHudBeats::SecondsOf(const FString& Clock)
{
    FString Minutes,Seconds;
    if(!Clock.Split(TEXT(":"),&Minutes,&Seconds)||Minutes.IsEmpty()||Seconds.Len()!=2||!Minutes.IsNumeric()||!Seconds.IsNumeric()){return -1;}
    return FCString::Atoi(*Minutes)*60+FCString::Atoi(*Seconds);
}
float LDHudBeats::ClockKnock(int32 Left,double Age)
{
    if(Left<0||Left>FlipFrom||Age<0.){return 1.f;}
    if(Left>BeatFrom){return LDHudFx::Settle(Age,1.10f,.22);}
    constexpr double Span=.26;
    if(Age>=Span){return 1.f;}
    return 1.f+.2f*(1.f-LDTween::Ease(LDTween::ECurve::Back,float(Age/Span)));
}
void LDHudBeats::ScaledText(const LDUIPaint::FContext& P,int32 Layer,const FString& Text,const FSlateFontInfo& Font,FVector2D At,
    const FLinearColor& Ink,FVector2D Align,float Scale)
{
    if(Text.IsEmpty()||Ink.A<=0.f){return;}
    const FVector2D Size=LDBroadcastPaint::Measure(Text,Font);
    const FVector2D TopLeft(FMath::RoundToDouble(At.X-Size.X*Align.X),FMath::RoundToDouble(At.Y-Size.Y*Align.Y));
    FSlateDrawElement::MakeText(P.Elements,Layer,P.Geometry.ToPaintGeometry(FVector2f(Size),FSlateLayoutTransform(FVector2f(TopLeft)),
        FSlateRenderTransform(Scale),FVector2f(Align)),Text,Font,ESlateDrawEffect::None,P.Fade(Ink));
}
void LDHudBeats::PaintFlip(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FClockFlip& Flip,const FSlateFontInfo& Font,
    const FLinearColor& Ink,double Now)
{
    const FVector2D Centre=Box.GetCenter();
    const double Age=Flip.At<0.?FlipSeconds:Now-Flip.At;
    if(Age>=FlipSeconds||Flip.Was.Len()!=Flip.Text.Len())
    {LDBroadcastPaint::Text(P,Layer,Flip.Text,Font,Centre,Ink,FVector2D(.5,.5));return;}
    // The figures that stay are drawn still; only the changed tail flips.
    int32 Same=0;
    while(Same<Flip.Text.Len()&&Flip.Text[Same]==Flip.Was[Same]){++Same;}
    const FVector2D Whole=LDBroadcastPaint::Measure(Flip.Text,Font);
    const double Left=Centre.X-Whole.X*.5;
    const FString Head=Flip.Text.Left(Same);
    const double TailX=Left+(Head.IsEmpty()?0.:LDBroadcastPaint::Measure(Head,Font).X);
    if(!Head.IsEmpty()){LDBroadcastPaint::Text(P,Layer,Head,Font,FVector2D(Left,Centre.Y),Ink,FVector2D(0.,.5));}
    const FString Old=Flip.Was.Mid(Same),New=Flip.Text.Mid(Same);
    const FVector2D TailSize=LDBroadcastPaint::Measure(New,Font);
    const double Top=Centre.Y-Whole.Y*.5,Mid=Centre.Y,Bottom=Centre.Y+Whole.Y*.5;
    const FBox2D Upper(FVector2D(TailX-2.,Top-2.),FVector2D(TailX+TailSize.X+2.,Mid)),Lower(FVector2D(TailX-2.,Mid),FVector2D(TailX+TailSize.X+2.,Bottom+2.));
    const float T=float(Age/FlipSeconds);
    // Behind: the new figure, dark at first and lit as the leaf comes down.
    const FLinearColor Behind=FMath::Lerp(Ink*.35f,Ink,LDTween::Ease(LDTween::ECurve::EaseIn,T)).CopyWithNewOpacity(Ink.A);
    const auto Leaf=[&](const FString& Words,const FLinearColor& LeafInk,float Fold,bool bLower)
    {
        // The leaf turns about the middle line: its height shrinks to nothing at 90 degrees; it is a card, so it hides what
        // stands behind it.
        const double Reach=(bLower?Bottom-Mid:Mid-Top)*double(FMath::Max(.02f,Fold))+1.;
        LDBroadcastPaint::Block(P,Layer+1,bLower?FBox2D(FVector2D(TailX-2.,Mid),FVector2D(TailX+TailSize.X+2.,Mid+Reach))
            :FBox2D(FVector2D(TailX-2.,Mid-Reach),FVector2D(TailX+TailSize.X+2.,Mid)),LDBroadcast::Panel);
        FSlateDrawElement::MakeText(P.Elements,Layer+2,P.Geometry.ToPaintGeometry(FVector2f(TailSize),FSlateLayoutTransform(FVector2f(TailX,Centre.Y-TailSize.Y*.5)),
            FSlateRenderTransform(FScale2f(1.f,FMath::Max(.02f,Fold))),FVector2f(.5f,.5f)),Words,Font,ESlateDrawEffect::None,P.Fade(LeafInk));
    };
    {
        // Above the middle: the old figure's leaf folds away from the new one, which is lit as it comes into view.
        LDHudBeats::FClip Clip(P,Upper);
        if(T<.5f){LDBroadcastPaint::Text(P,Layer,New,Font,FVector2D(TailX,Centre.Y),Behind,FVector2D(0.,.5));Leaf(Old,Ink,FMath::Cos(T*UE_PI),false);}
        else{LDBroadcastPaint::Text(P,Layer,New,Font,FVector2D(TailX,Centre.Y),Ink,FVector2D(0.,.5));}
    }
    {
        // Below it: the old figure stays until the new leaf comes down over it.
        LDHudBeats::FClip Clip(P,Lower);
        LDBroadcastPaint::Text(P,Layer,Old,Font,FVector2D(TailX,Centre.Y),Ink,FVector2D(0.,.5));
        if(T>=.5f){Leaf(New,Ink,-FMath::Cos(T*UE_PI),true);}
        // The falling leaf's shadow over the lower half.
        const float Shade=.55f*float(FMath::Sin(double(T)*UE_DOUBLE_PI));
        LDBroadcastPaint::Block(P,Layer+3,Lower,LDBroadcast::Ink.CopyWithNewOpacity(Shade));
    }
}
float LDHudBeats::DeliverBarHeight(float Progress,int64 DeliverMs)
{
    if(DeliverMs<=0||Progress<0.f){return 3.f;}
    const float LastShare=FMath::Min(1.f,1000.f/float(DeliverMs));
    const float Into=(Progress-(1.f-LastShare))/LastShare;
    return FMath::Lerp(3.f,6.f,LDTween::Ease(LDTween::ECurve::EaseOut,Into));
}
float LDHudBeats::DeliverBeatAt(int32 Beat,int64 DeliverMs)
{
    if(DeliverMs<=0){return 1.f;}
    const float LastShare=FMath::Min(1.f,1000.f/float(DeliverMs));
    return 1.f-LastShare+LastShare*float(FMath::Clamp(Beat,0,4))/4.f;
}
float LDHudBeats::DeliverGold(float Progress,int64 DeliverMs)
{
    if(DeliverMs<=0||Progress<0.f){return 0.f;}
    const float LastShare=FMath::Min(1.f,1000.f/float(DeliverMs));
    return FMath::Clamp((Progress-(1.f-LastShare))/LastShare,0.f,1.f);
}

// ---- 09 ----
bool LDHudBeats::FOverflowWatch::Observe(uint32 Match,int32 Level,int32 MaxLevel,int64 PointsEarned,bool bLevelUp,double Now)
{
    if(Match!=SeenMatch){*this=FOverflowWatch();SeenMatch=Match;}
    const bool bGrant=SeenPoints>=0&&PointsEarned>SeenPoints&&!bLevelUp&&MaxLevel>0&&Level>=MaxLevel;
    if(bGrant){At=Now;Points=PointsEarned-SeenPoints;}
    SeenPoints=PointsEarned;
    return bGrant;
}

// ---- 10 ----
float LDHudBeats::RespawnShown(double Age,float Health)
{
    if(Age<0.){return 0.f;}
    const float Lit=float(FMath::Min(double(RespawnCells),FMath::FloorToDouble(Age/CellSeconds)+1.));
    return FMath::Min(Health,Lit/float(RespawnCells));
}
float LDHudBeats::CellFlash(int32 Cell,double Age)
{
    const double Own=Age-double(Cell)*CellSeconds;
    return Own<0.||Own>=CellFlashSeconds?0.f:1.f-float(Own/CellFlashSeconds);
}
float LDHudBeats::SlotDark(int32 Index,double Age)
{
    if(Age<0.){return 1.f;}
    return 1.f-LDTween::Progress(Age-double(Index)*SlotStagger,SlotBrightSeconds,LDTween::ECurve::EaseOut);
}
double LDHudBeats::RespawnSeconds()
{
    return FMath::Max(double(RespawnCells)*CellSeconds+CellFlashSeconds,4.*SlotStagger+SlotBrightSeconds+.38);
}

// ---- 11 ----
LDHudBeats::FChargeState LDHudBeats::ChargeStateOf(int64 ReadyAtMs,int64 NowMs,int32 Charges,int64 ChargeMs)
{
    FChargeState State;
    const int32 Full=FMath::Max(Charges,1);
    State.Ready=LDCombatSourceRules::ChargesReady(ReadyAtMs,NowMs,Full,ChargeMs);
    if(State.Ready<Full&&ChargeMs>0)
    {
        // The one recovering now is the first not ready: what is left of its own recovery (as the pointer arcs read it).
        const int64 Left=(ReadyAtMs-NowMs)%ChargeMs;
        State.Refill=FMath::Clamp(1.f-float(double(Left>0?Left:ChargeMs)/double(ChargeMs)),0.f,1.f);
    }
    return State;
}
LDHudBeats::EChargeChange LDHudBeats::FChargeWatch::Observe(uint32 Match,uint32 Life,int32 InCharges,int64 ReadyAtMs,int64 ChargeMs,int64 NowMs,double Now)
{
    if(InCharges<=1){Reset();return EChargeChange::None;}
    const int32 NowReady=ChargeStateOf(ReadyAtMs,NowMs,InCharges,ChargeMs).Ready;
    if(!bSeen||Match!=SeenMatch||Life!=SeenLife||InCharges!=Charges)
    {
        Reset();
        SeenMatch=Match;SeenLife=Life;Charges=InCharges;Ready=NowReady;SeenReadyAtMs=ReadyAtMs;bSeen=true;
        return EChargeChange::None;
    }
    EChargeChange Out=EChargeChange::None;
    if(NowReady<Ready&&ReadyAtMs>SeenReadyAtMs){Out=EChargeChange::Spend;SpentAt=Now;SpentPip=NowReady;}
    else if(NowReady>Ready&&ReadyAtMs<=SeenReadyAtMs)
    {
        Out=EChargeChange::Back;BackAt=Now;BackPip=NowReady-1;
        if(NowReady>=Charges){FullAt=Now;}
    }
    Ready=NowReady;SeenReadyAtMs=ReadyAtMs;
    return Out;
}
bool LDHudBeats::FChargeWatch::IsMoving(double Now) const
{
    const auto Within=[Now](double At,double Span){return At>=0.&&Now-At<Span;};
    return Within(SpentAt,SpendShardSeconds+.05)||Within(BackAt,BackFaceSheenAt+BackFaceSheenSeconds+.05)||Within(FullAt,FullSheenDelay+FullSheenSeconds+.05);
}
bool LDHudBeats::ChargeLipShown(int32 Charges,double CapsuleAge,double CapsuleSeconds)
{
    return Charges>1&&!(CapsuleAge>=0.&&CapsuleAge<CapsuleSeconds);
}
float LDHudBeats::SpendDip(double Age)
{
    if(Age<0.||Age>=SpendDipSeconds){return 0.f;}
    // Down the whole way in SpendDipDownSeconds, then back up over the rest as it eases out.
    if(Age<SpendDipDownSeconds){return SpendDipPx*LDTween::Ease(LDTween::ECurve::EaseOut,float(Age/SpendDipDownSeconds));}
    return SpendDipPx*(1.f-LDTween::Ease(LDTween::ECurve::EaseOut,float((Age-SpendDipDownSeconds)/(SpendDipSeconds-SpendDipDownSeconds))));
}
float LDHudBeats::BackPop(double Age)
{
    if(Age<0.||Age>=BackPopSeconds){return 1.f;}
    const double T=Age/BackPopSeconds;
    return 1.f+.6f*float(FMath::Sin(UE_DOUBLE_PI*T)*(1.-T))+(LDHudFx::Arrive(Age,BackPopSeconds)-1.f)*.6f;
}
float LDHudBeats::RefillHeat(float Refill)
{
    return .6f+.4f*FMath::Clamp((Refill-.8f)/.2f,0.f,1.f);
}
float LDHudBeats::ArcFlashWhite(double Age)
{
    return Age<0.||Age>=ArcFlashSeconds?0.f:1.f-float(Age/ArcFlashSeconds);
}
void LDHudBeats::Splinters(const LDUIPaint::FContext& P,int32 Layer,FVector2D At,const FLinearColor& Ink,double Age,double Duration,int32 Count,float Reach,int32 Seed)
{
    if(Age<0.||Age>=Duration||Count<=0){return;}
    const float T=float(Age/Duration),Out=LDTween::Ease(LDTween::ECurve::EaseOut,T);
    for(int32 Index=0;Index<Count;++Index)
    {
        const double Angle=double(Index)/double(Count)*UE_DOUBLE_TWO_PI+double(Seed)*.7+(Index%2)*.3;
        const double Reached=double(Reach*Out)*(.7+.3*double((Index*37+Seed*11)%5)/4.);
        const FVector2D Way(FMath::Cos(Angle),FMath::Sin(Angle));
        const FVector2D Tip=At+FVector2D(Way.X*Reached,Way.Y*Reached*.8+40.*double(T)*double(T));
        P.Line(Layer,Tip,Tip-Way*(6.*double(1.f-T)),Ink.CopyWithNewOpacity(Ink.A*(1.f-T)),2.f);
    }
}
void LDHudBeats::PaintChargeLip(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Lip,const FChargeState& State,int32 Charges,
    const FChargeWatch& Watch,double Now,bool bReduced)
{
    const int32 Count=FMath::Max(Charges,1);
    LDBroadcastPaint::FillSlab(P,Layer,Lip,LDBroadcast::Ink.CopyWithNewOpacity(.88f));
    constexpr double Gap=5.;
    const double Left=Lip.Min.X+5.,Right=Lip.Max.X-3.,Top=Lip.Min.Y+4.,Bottom=Lip.Max.Y-3.;
    const double Wide=(Right-Left-Gap*double(Count-1))/double(Count);
    if(Wide<=2.||Bottom-Top<=2.){return;}
    const FLinearColor Cyan=LDInk::QuickWit;
    for(int32 Pip=0;Pip<Count;++Pip)
    {
        const double X=Left+double(Pip)*(Wide+Gap);
        const FBox2D Seg(FVector2D(X,Top),FVector2D(X+Wide,Bottom));
        float Fill=Pip<State.Ready?1.f:Pip==State.Ready?State.Refill:0.f;
        const double SpendAge=Watch.SpentPip==Pip&&Watch.SpentAt>=0.?Now-Watch.SpentAt:-1.;
        const bool bDraining=SpendAge>=0.&&SpendAge<SpendDrainSeconds;
        // A spend drains it from the right; a second dash hands the recovering share to the left one (the rule's own state).
        if(bDraining){Fill=FMath::Lerp(1.f,Fill,LDTween::Ease(LDTween::ECurve::EaseOut,float(SpendAge/SpendDrainSeconds)));}
        const double BackAge=Watch.BackPip==Pip&&Watch.BackAt>=0.&&Now-Watch.BackAt<.6?Now-Watch.BackAt:-1.;
        LDBroadcastPaint::FillSlab(P,Layer+1,Seg,LDInk::BarWell);
        const double Mid=Seg.GetCenter().Y,Half=Seg.GetExtent().Y*double(BackAge>=0.?BackPop(BackAge):1.f);
        const FBox2D Shown(FVector2D(Seg.Min.X,Mid-Half),FVector2D(Seg.Max.X,Mid+Half));
        if(Fill>=1.f-1e-4f&&!bDraining)
        {
            const FLinearColor Ink=BackAge>=0.?FMath::Lerp(LDBroadcast::White,Cyan,LDTween::Progress(BackAge,BackWhiteSeconds,LDTween::ECurve::EaseOut)):Cyan;
            LDBroadcastPaint::FillSlab(P,Layer+2,Shown,Ink);
            // Lit above, shaded below: a charge in hand.
            P.Polygon(Layer+3,LDBroadcastPaint::Slab(Shown),LDUIPaint::FFill::Linear(180.f,{{0.f,LDBroadcast::White.CopyWithNewOpacity(.35f)},
                {.5f,LDBroadcast::White.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Ink.CopyWithNewOpacity(.22f)}}));
        }
        else if(Fill>0.f)
        {
            const double Front=Seg.Min.X+Wide*double(Fill);
            const FBox2D Part(FVector2D(Seg.Min.X,Shown.Min.Y),FVector2D(FMath::Max(Front,Seg.Min.X+1.),Shown.Max.Y));
            if(bDraining)
            {
                LDBroadcastPaint::FillSlab(P,Layer+2,Part,Cyan);
                P.Line(Layer+3,FVector2D(Front+1.,Seg.Min.Y-2.),FVector2D(Front-1.,Seg.Max.Y+2.),LDBroadcast::White,2.5f);
            }
            else
            {
                // Recovering: dark tail, bright head, and a glowing front that brightens over the last fifth.
                P.Polygon(Layer+2,LDBroadcastPaint::Slab(Part),LDUIPaint::FFill::Linear(90.f,{{0.f,Cyan.CopyWithNewOpacity(.28f)},{1.f,Cyan.CopyWithNewOpacity(.7f)}}));
                const float Heat=RefillHeat(Fill);
                const FBox2D Edge(FVector2D(Front-1.5,Seg.Min.Y-2.),FVector2D(Front+.5,Seg.Max.Y+2.));
                P.Halo(Layer+3,LDUIPaint::EShape::Rounded,Edge,0.f,Cyan.CopyWithNewOpacity(.8f*Heat),5.f);
                LDBroadcastPaint::Block(P,Layer+4,Edge,LDBroadcast::White.CopyWithNewOpacity(Heat));
            }
        }
        if(SpendAge>=0.)
        {
            if(SpendAge<SpendEdgeSeconds)
            {
                const float Gone=1.f-float(SpendAge/SpendEdgeSeconds);
                P.Line(Layer+4,FVector2D(Seg.Max.X-1.,Seg.Min.Y-3.*Gone),FVector2D(Seg.Max.X-3.,Seg.Max.Y+3.*Gone),LDBroadcast::White.CopyWithNewOpacity(Gone),2.f);
            }
            if(!bReduced){Splinters(P,Layer+5,Seg.GetCenter(),Cyan,SpendAge,SpendShardSeconds,SpendShards,24.f,Pip+2);}
        }
        if(BackAge>=0.)
        {
            const FBox2D Around=LDUIPaint::Grow(Seg,1.f);
            LDFx::Burst(P,Layer+4,Around,Cyan,BackAge,1.7f,.32,2.f);
            LDFx::Burst(P,Layer+4,Around,LDBroadcast::White,BackAge-BackBurstGap,1.35f,.26,1.5f);
        }
    }
    // Every charge back: one white sweep along the lip.
    if(Watch.FullAt>=0.){LDFx::Sheen(P,Layer+5,Lip,Now-Watch.FullAt-FullSheenDelay,LDBroadcast::White.CopyWithNewOpacity(.85f),FullSheenSeconds,true);}
}

// ---- 12 ----
TArray<uint64> LDHudBeats::FAssistWatch::Observe(uint32 Match,const TArray<FLDKillNotice>& Notices,const FGuid& Self,TConstArrayView<FGuid> Trending,double Now)
{
    TArray<uint64> Out;
    if(Match!=SeenMatch){Pays.Reset();SeenSerial=0;bPrimed=false;TrendingWas.Reset();LooseAt=-1.;SeenMatch=Match;}
    uint64 Top=SeenSerial;
    for(const FLDKillNotice& Notice:Notices){Top=FMath::Max(Top,Notice.Serial);}
    if(bPrimed&&Self.IsValid())
    {
        for(const FLDKillNotice& Notice:Notices)
        {
            if(Notice.Serial<=SeenSerial||!Notice.Assisters.Contains(Self)){continue;}
            FPay& Pay=Pays.AddDefaulted_GetRef();
            Pay.Serial=Notice.Serial;Pay.Victim=Notice.Victim;Pay.At=Now;
            Pay.bTrending=Notice.Victim.IsValid()&&(Trending.Contains(Notice.Victim)||TrendingWas.Contains(Notice.Victim));
            if(LooseAt>=0.&&Now-LooseAt<=AssistLookBackSeconds)
            {
                Pay.XP=LooseXP;Pay.Points=LoosePoints;Pay.PaidAt=LooseAt;Pay.bLevelUp=bLooseLevelUp;Pay.bEarly=true;
                LooseAt=-1.;
            }
            Out.Add(Notice.Serial);
        }
    }
    bPrimed=true;SeenSerial=Top;
    TrendingWas=TArray<FGuid>(Trending.GetData(),Trending.Num());
    while(Pays.Num()>AssistMostPays){Pays.RemoveAt(0);}
    return Out;
}
LDHudBeats::FAssistWatch::FPay* LDHudBeats::FAssistWatch::ObserveGrowth(uint32 Match,int64 XP,int64 Points,int64 LevelPoints,bool bLevelUp,double Now)
{
    SampleXP=0;SamplePoints=0;
    if(!bGrowthPrimed||Match!=GrowthMatch)
    {
        GrowthMatch=Match;SeenXP=XP;SeenPoints=Points;bGrowthPrimed=true;LooseAt=-1.;
        return nullptr;
    }
    const int64 GainXP=FMath::Max<int64>(0,XP-SeenXP),GainPoints=FMath::Max<int64>(0,Points-SeenPoints-FMath::Max<int64>(0,LevelPoints));
    SeenXP=XP;SeenPoints=Points;
    if(GainXP<=0&&GainPoints<=0){return nullptr;}
    for(FPay& Pay:Pays)
    {
        if(Pay.IsPaid()||Now-Pay.At>AssistPayWaitSeconds){continue;}
        Pay.XP=GainXP;Pay.Points=GainPoints;Pay.PaidAt=Now;Pay.bLevelUp=bLevelUp;
        SampleXP=GainXP;SamplePoints=GainPoints;
        return &Pay;
    }
    LooseAt=Now;LooseXP=GainXP;LoosePoints=GainPoints;bLooseLevelUp=bLevelUp;
    return nullptr;
}
const LDHudBeats::FAssistWatch::FPay* LDHudBeats::FAssistWatch::Find(uint64 Serial) const
{
    return Pays.FindByPredicate([Serial](const FPay& Pay){return Pay.Serial==Serial;});
}
void LDHudBeats::FAssistWatch::Drop(uint64 Serial)
{
    Pays.RemoveAll([Serial](const FPay& Pay){return Pay.Serial==Serial;});
}
bool LDHudBeats::IsBountyAssist(const FAssistWatch::FPay& Pay,int64 AssistPoints)
{
    return Pay.bTrending&&Pay.IsPaid()&&Pay.Points>FMath::Max<int64>(0,AssistPoints);
}
int32 LDHudBeats::AssistPointMotes(int64 Points)
{
    return int32(FMath::Clamp<int64>(Points,0,AssistPointMotesMost));
}
double LDHudBeats::AssistRollStart(double PaidAge)
{
    return FMath::Max(AssistRollAt,PaidAge);
}
int64 LDHudBeats::AssistRolled(int64 Value,double Age,double PaidAge,bool bAtLeastOne)
{
    const double Since=Age-AssistRollStart(PaidAge);
    if(Since<0.||Value<=0){return 0;}
    const int64 Shown=FMath::Min(Value,int64(FMath::RoundToDouble(double(Value)*double(LDTween::Progress(Since,AssistRollSeconds,LDTween::ECurve::EaseOut)))));
    return bAtLeastOne?FMath::Max<int64>(1,Shown):Shown;
}
double LDHudBeats::AssistXPMoteLeave(int32 Index,double PaidAge)
{
    return FMath::Max(AssistXPMoteAt,PaidAge)+double(Index)*AssistXPMoteGap;
}
double LDHudBeats::AssistPointMoteLeave(int32 Index,double PaidAge)
{
    return FMath::Max(AssistPointMoteAt,PaidAge)+double(Index)*AssistPointMoteGap;
}
double LDHudBeats::AssistTailSeconds(double PaidAge)
{
    const double Motes=FMath::Max(AssistXPMoteLeave(AssistXPMotes-1,PaidAge)+AssistXPMoteFly,AssistPointMoteLeave(AssistPointMotesMost-1,PaidAge)+AssistPointMoteFly);
    return FMath::Max(AssistSeconds,Motes+.4);
}
