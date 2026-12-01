#include "UI/LDWorkshop.h"
#include "Blueprint/WidgetTree.h"
#include "Character/LDCastLook.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "Components/CanvasPanel.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDComponentStorage.h"
#include "UI/LDStatBar.h"
#include "UI/LDTerms.h"
#include "UI/LDUIFonts.h"
#include "UI/LDUIIcons.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDWorkshopModel.h"
#include "Vision/LDWorldViewRelay.h"

using namespace LDBuildRing;
using LDRingPaint::FPainter;

namespace
{
// The approved comp's measures (design px at 1080p, Artifacts/Audits/LowLoadUI/_src/b2.html).
constexpr float WingEdge=36.f;            // the wings' outer margin
constexpr float WingWidth=600.f;
constexpr float HeadTop=134.f;        // the left wing's 构筑 header and the right wing's first section
constexpr float TableTop=186.f;       // the stat strip, then the table rows
constexpr float RowGap=8.f;
constexpr float KeyWidth=54.f;
constexpr float CardSize=52.f;
constexpr float CardPitch=60.f;
constexpr float SkillRow=112.f;
constexpr float StripHeight=60.f;
constexpr float LockedRow=50.f;
constexpr float BodyRow=76.f;
constexpr float OpenBatch=232.f;
constexpr float FoldedBatch=52.f;
constexpr float BatchGap=6.f;
constexpr float SectionGap=12.f;       // between the right wing's sections
constexpr float SectionHead=34.f;      // the library's and the shop's header lines (they fold the section)
constexpr int32 LibraryColumns=6;
constexpr float LibraryCell=86.f;
constexpr float LibraryGap=7.f;
constexpr float StatCell=66.f;         // a stat cell (glyph and points, name, keystone line)
constexpr float StatCellCompact=44.f;  // when the table leaves no room: glyph and points, keystone line
constexpr float WorkshopStatGap=8.f;
constexpr int32 ShopColumns=2;
constexpr float ShopRow=58.f;
constexpr float ShopGap=8.f;
constexpr float HoverWidth=290.f;
constexpr float GroupHead=22.f;        // a library group's heading
constexpr float RingHub=39.f;          // the field marking menu's centre hub
constexpr float RingInner=68.f;        // generous negative-space moat outside the hub
constexpr float RingOuter=154.f;       // sleek annular outer rim (no pizza-slice wedge)
constexpr float RingArcRadius=164.f;   // single minimalist keystone progress arc outside each sector
constexpr float RingEdgePad=28.f;      // viewport clamp padding outside RingOuter
// The ring's hover detail (design px; rows scale with text): padding, row heights and the rule's wrap width.
constexpr float CalloutPadX=16.f;
constexpr float CalloutPadY=12.f;
constexpr float CalloutHeadRow=24.f;
constexpr float CalloutGainRow=27.f;
constexpr float CalloutDivider=12.f;
constexpr float CalloutKsRow=19.f;
constexpr float CalloutRuleRow=17.f;
constexpr float CalloutRuleWrap=232.f;
constexpr int32 RingBurst=5;           // a right click on a wedge
constexpr double RingOpenTime=.115;    // cursor-outward bloom
constexpr double RingCloseTime=.082;   // inward collapse on key release
constexpr double RingConfirmTime=.22;  // server-confirmed point pop & arc shimmer
constexpr double RingKeystoneTime=.48; // restrained keystone unlock wave
constexpr double FlyTime=.8;           // arriving points' flight to the chip, then the chip's flash
constexpr double FlashTime=.35;
// Motion (seconds): the wings slide in from their edges and the batches deal; nothing holds back a click or a key.
constexpr double OpenTime=.16;
constexpr double DealTime=.16;
constexpr double DealStagger=.03;

FLinearColor ElementInk(ELDDemoElement Element)
{
    switch(Element)
    {
    case ELDDemoElement::Fire: return LDBroadcast::Fire;
    case ELDDemoElement::Water: return LDBroadcast::Water;
    case ELDDemoElement::Electric: return LDBroadcast::Shock;
    case ELDDemoElement::Chill: return LDBroadcast::Chill;
    case ELDDemoElement::Rot: return LDBroadcast::Rot;
    default: return LDBroadcast::Mute;
    }
}
// The element a card carries (none for most): its strip colour.
ELDDemoElement CardElement(const FLDDemoContentDefinitions* Content,FName Definition)
{
    const FLDDemoCardDefinition* Card=LDHUD::CardDefinitionOf(Content,Definition);
    if(!Card){return ELDDemoElement::None;}
    const FLDDemoCardDefinition* Cards[]={Card};
    return LDCastLook::MainElement(LDCastLook::ElementsOf(Cards));
}
FBox2D Grow(const FBox2D& Box,float By){return FBox2D(Box.Min-FVector2D(By,By),Box.Max+FVector2D(By,By));}
// A rounded rectangle's outline, clockwise from the top-left corner, closed (its first point repeated at the end).
TArray<FVector2D> RoundRect(const FBox2D& Box,float Radius,int32 Segments=5)
{
    const float R=FMath::Clamp(Radius,0.f,float(FMath::Min(Box.GetSize().X,Box.GetSize().Y))*.5f);
    const FVector2D Corners[4]={FVector2D(Box.Min.X+R,Box.Min.Y+R),FVector2D(Box.Max.X-R,Box.Min.Y+R),
        FVector2D(Box.Max.X-R,Box.Max.Y-R),FVector2D(Box.Min.X+R,Box.Max.Y-R)};
    TArray<FVector2D> Out;
    for(int32 Corner=0;Corner<4;++Corner)
    {
        const float From=180.f+90.f*Corner;
        for(int32 Index=0;Index<=Segments;++Index)
        {
            const float T=FMath::DegreesToRadians(From+90.f*Index/Segments);
            Out.Add(Corners[Corner]+FVector2D(FMath::Cos(T),FMath::Sin(T))*R);
        }
    }
    const FVector2D First=Out[0];
    Out.Add(First);
    return Out;
}
FBox2D BoxAt(FVector2D Min,FVector2D Size){return FBox2D(Min,Min+Size);}
// The place of the rule on a skill row (after its element copies), or INDEX_NONE when the row holds only one kind.
int32 RuleAfter(const FHost& Host)
{
    int32 Elements=0,Others=0;
    for(const FCard& Card:Host.Cards){(Card.Group==ECardGroup::Element?Elements:Others)+=Card.Copies;}
    return Elements>0&&Others>0?Elements:INDEX_NONE;
}
// The library grid's height (design px): per run of a group, its heading and its lines of cells.
float LibraryHeight(const TArray<FCard>& Hand)
{
    float H=0.f;
    int32 Run=0;
    for(int32 Index=0;Index<=Hand.Num();++Index)
    {
        if(Index>0&&(Index==Hand.Num()||Hand[Index].Group!=Hand[Index-1].Group))
        {
            H+=GroupHead+FMath::DivideAndRoundUp(Run,LibraryColumns)*(LibraryCell+LibraryGap);
            Run=0;
        }
        ++Run;
    }
    return H;
}
// The board's smoked glass, the field ring's materials: a cool deep tint that lifts toward the top, an ice rim catching light,
// ember only where the player acts.
namespace Glass
{
const FLinearColor Deep=FLinearColor(FColor(0x07,0x0B,0x10));
const FLinearColor Lift=FLinearColor(FColor(0x26,0x31,0x3C));
const FLinearColor Ice=FLinearColor(FColor(0xF4,0xF7,0xFA));
const FLinearColor Mist=FLinearColor(FColor(0xB4,0xBF,0xC9));
const FLinearColor Dim=FLinearColor(FColor(0x7C,0x89,0x95));
const FLinearColor Ember=FLinearColor(FColor(0xFF,0x7A,0x2E));
// A panel: rounded, lit from its top edge, with a hairline rim that firms up and whitens as Lit rises (hover, selection).
void Panel(FPainter& P,const FBox2D& Box,float U,float Lit=0.f,float Radius=8.f,float Alpha=1.f)
{
    const float R=Radius*U;
    TArray<FVector2D> Shape=RoundRect(Box,R);
    TArray<FVector2D> Fill=Shape;Fill.Pop();
    const float Top=float(Box.Min.Y),H=FMath::Max(1.f,float(Box.GetSize().Y));
    P.FillShaded(Fill,[&](FVector2D At)
    {
        const float T=FMath::Clamp((float(At.Y)-Top)/H,0.f,1.f);
        return LDRingPaint::Mix(Lift,Deep,FMath::Lerp(.45f,1.f,T)).CopyWithNewOpacity(FMath::Lerp(.62f,.74f,T)*Alpha);
    });
    P.Stroke(Shape,FMath::Lerp(1.f,1.6f,Lit)*U,Ice.CopyWithNewOpacity(FMath::Lerp(.09f,.92f,Lit)*Alpha));
    // The sheen along the top edge, brightest in the middle.
    const float Y=Top+1.f*U;
    const FVector2D Mid(Box.GetCenter().X,Y);
    P.Stroke({FVector2D(Box.Min.X+R,Y),Mid},1.f*U,Ice.CopyWithNewOpacity(0.f),false,Ice.CopyWithNewOpacity(.2f*Alpha));
    P.Stroke({Mid,FVector2D(Box.Max.X-R,Y)},1.f*U,Ice.CopyWithNewOpacity(.2f*Alpha),false,Ice.CopyWithNewOpacity(0.f));
}
// A rim alone, round-cornered.
void Rim(FPainter& P,const FBox2D& Box,float U,float Width,const FLinearColor& Color,float Radius=8.f)
{
    P.Stroke(RoundRect(Box,Radius*U),Width*U,Color);
}
// A pill button; returns the ink of its content (dim when it cannot act).
FLinearColor Pill(FPainter& P,const FBox2D& Box,float U,bool bHot,bool bOff,const FLinearColor& Accent=Ice,bool bReady=false)
{
    const float R=float(Box.GetSize().Y)*.5f/FMath::Max(U,.01f);
    TArray<FVector2D> Fill=RoundRect(Box,R*U,6);Fill.Pop();
    P.Fill(Fill,bReady?Accent.CopyWithNewOpacity(.16f):Deep.CopyWithNewOpacity(.55f));
    Rim(P,Box,U,bHot?1.5f:1.f,Accent.CopyWithNewOpacity(bHot?.9f:bReady?.7f:.16f),R);
    return bOff?Dim:bReady||bHot?Accent:Ice.CopyWithNewOpacity(.9f);
}
}
// The chip's ring key label (按住 C).
FString RingKeyLabel(const FString& Key){return FString(TEXT("按住 "))+(Key.IsEmpty()?FString(TEXT("C")):Key);}
TArray<FVector2D> RectOf(const FBox2D& Box){return {Box.Min,FVector2D(Box.Max.X,Box.Min.Y),Box.Max,FVector2D(Box.Min.X,Box.Max.Y)};}
// The broadcast lean of chips and tabs: the top-left corner cut in by Left, the bottom-right by Right.
TArray<FVector2D> Lean(const FBox2D& Box,float Left,float Right)
{
    return {FVector2D(Box.Min.X+Left,Box.Min.Y),FVector2D(Box.Max.X,Box.Min.Y),FVector2D(Box.Max.X-Right,Box.Max.Y),FVector2D(Box.Min.X,Box.Max.Y)};
}
// A body card's cut top-right corner.
TArray<FVector2D> Cut(const FBox2D& Box,float By)
{
    return {Box.Min,FVector2D(Box.Max.X-By,Box.Min.Y),FVector2D(Box.Max.X,Box.Min.Y+By),Box.Max,FVector2D(Box.Min.X,Box.Max.Y)};
}
// A square rule of Width inside Box.
void Frame(FPainter& P,const FBox2D& Box,float Width,const FLinearColor& Color)
{
    const float W=FMath::Min(Width,float(FMath::Min(Box.GetSize().X,Box.GetSize().Y))*.5f);
    P.Fill(RectOf(FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+W))),Color);
    P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Max.Y-W),Box.Max)),Color);
    P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Min.Y+W),FVector2D(Box.Min.X+W,Box.Max.Y-W))),Color);
    P.Fill(RectOf(FBox2D(FVector2D(Box.Max.X-W,Box.Min.Y+W),FVector2D(Box.Max.X,Box.Max.Y-W))),Color);
}
bool Touches(const FBox2D& A,const FBox2D& B){return A.Min.X<B.Max.X-.5&&B.Min.X<A.Max.X-.5&&A.Min.Y<B.Max.Y-.5&&B.Min.Y<A.Max.Y-.5;}
// The page's faces at a design px size times Scale (local units per design px): Source Han Sans Regular, Bold and Heavy, and
// the condensed italic figure face of numbers and keys.
enum class EFace : uint8 { Regular, Bold, Heavy, Figure };
FSlateFontInfo Face(EFace Kind,float DesignPx,float Scale)
{
    // 1 pt = 4/3 px: a design px size reads at 0.75 pt.
    const float Points=FMath::Max(1.f,DesignPx*.75f*Scale);
    switch(Kind)
    {
    case EFace::Regular: return LDUIFonts::Font(LDUIFonts::ERole::Body,Points);
    case EFace::Figure: return LDUIFonts::Font(LDUIFonts::ERole::Figure,Points);
    case EFace::Heavy:
    {
        FSlateFontInfo Font=LDUIFonts::Font(LDUIFonts::ERole::Strong,Points);
        Font.TypefaceFontName=FName(TEXT("Heavy"));
        return Font;
    }
    default: return LDUIFonts::Font(LDUIFonts::ERole::Strong,Points);
    }
}
float WidthOf(const FString& Text,const FSlateFontInfo& Font){return float(LDRingPaint::Measure(Text,Font).X);}
FString Diamonds(int32 Count){FString Out;for(int32 Index=0;Index<Count;++Index){Out+=TEXT("◆");}return Out;}
// One line of Text inside Width, ellipsised.
FString OneLine(const FString& Text,const FSlateFontInfo& Font,float Width)
{
    const TArray<FString> Lines=LDRingPaint::Wrap(Text,Font,Width,1);
    return Lines.IsEmpty()?FString():Lines[0];
}
// The attributes a stat's points raise, with their current values (the stat row's grey line).
FString StatLine(TConstArrayView<FDerived> Derived,int32 Stat)
{
    TArray<FString> Parts;
    for(const FDerived& Row:Derived){if(Row.Source==Stat){Parts.Add(Row.Name+TEXT(" ")+Row.Value);}}
    return FString::Join(Parts,TEXT(" "));
}
// Seconds as the table writes them: 7s, 6.5s.
FString Seconds(int64 Ms)
{
    return Ms%1000==0?FString::Printf(TEXT("%llds"),Ms/1000):FString::Printf(TEXT("%.1fs"),double(Ms)/1000.);
}
FString Points(int64 P2){return FString::Printf(TEXT("%lld"),(P2+50)/100);}
// A change line "伤害 45 → 79" as its step ("伤害 +34", "劲 +8", "冷却 +2s"); a line without two numbers stays as it is.
FString StepOf(const FString& Change)
{
    FString Head,Tail;
    if(!Change.Split(TEXT("→"),&Head,&Tail)){return Change;}
    Head.TrimStartAndEndInline();Tail.TrimStartAndEndInline();
    int32 Space=INDEX_NONE;
    if(!Head.FindLastChar(TEXT(' '),Space)){return Change;}
    const FString Label=Head.Left(Space).Replace(TEXT("劲耗"),TEXT("劲"));
    FString From=Head.Mid(Space+1),To=Tail;
    FString Unit;
    while(!To.IsEmpty()&&!FChar::IsDigit(To[To.Len()-1])){Unit=To.Right(1)+Unit;To.LeftChopInline(1);}
    while(!From.IsEmpty()&&!FChar::IsDigit(From[From.Len()-1])){From.LeftChopInline(1);}
    if(From.IsEmpty()||To.IsEmpty()||!From.IsNumeric()||!To.IsNumeric()){return Change;}
    const double Step=FCString::Atod(*To)-FCString::Atod(*From);
    FString Number=FString::SanitizeFloat(FMath::Abs(Step),0);
    if(Number.EndsWith(TEXT(".0"))){Number.LeftChopInline(2);}
    return FString::Printf(TEXT("%s %s%s%s"),*Label,Step>=0.?TEXT("+"):TEXT("-"),*Number,*Unit);
}
// A cost the card adds: more 劲, a longer cooldown or windup.
bool IsCost(const FString& Change)
{
    return Change.StartsWith(TEXT("劲耗"))||Change.StartsWith(LDTerms::WorkshopCooldown)||Change.StartsWith(TEXT("前摇 +"));
}
// The small painted marks: a fold triangle (open points down), a check and a cross.
void PaintFold(FPainter& P,FVector2D Centre,float Size,bool bOpen,const FLinearColor& Color)
{
    const float H=Size*.5f;
    if(bOpen){P.Fill({Centre+FVector2D(-H,-H*.6f),Centre+FVector2D(H,-H*.6f),Centre+FVector2D(0.,H*.6f)},Color);}
    else{P.Fill({Centre+FVector2D(-H*.6f,-H),Centre+FVector2D(H*.6f,0.),Centre+FVector2D(-H*.6f,H)},Color);}
}
void PaintCheck(FPainter& P,FVector2D Min,float Size,bool bYes,const FLinearColor& Color)
{
    const float S=Size,W=FMath::Max(2.f,S*.14f);
    if(bYes){P.Stroke({Min+FVector2D(S*.12f,S*.52f),Min+FVector2D(S*.4f,S*.8f),Min+FVector2D(S*.9f,S*.18f)},W,Color);}
    else{P.Stroke({Min+FVector2D(S*.18f,S*.18f),Min+FVector2D(S*.82f,S*.82f)},W,Color);P.Stroke({Min+FVector2D(S*.82f,S*.18f),Min+FVector2D(S*.18f,S*.82f)},W,Color);}
}
// The host form a card goes on: a build card sits on a (crafted) skill row.
ELDCardForm HostFormOf(ELDCardForm Form){return Form==ELDCardForm::Build?ELDCardForm::Skill:Form;}
// The painted line icons of the page's buttons (no text): reroll, stash, the batches' stack, the library's tray, the stats'
// pentagon, the shop's bag, the respec's turn and pentagon. Size is the icon's height in local units.
enum class EIcon : uint8 { Reroll, Stash, Stack, Tray, Radar, Bag, Reset };
float IconWidth(EIcon Icon){return Icon==EIcon::Tray?1.1f:Icon==EIcon::Bag?.9f:1.f;}
void PaintIcon(FPainter& P,EIcon Icon,FVector2D Min,float Size,const FLinearColor& Color)
{
    const float S=Size/20.f;
    const auto At=[&](float X,float Y){return Min+FVector2D(X*S,Y*S);};
    const float W=2.4f*S;
    const auto Circle=[&](FVector2D C,float R,float From,float To){return LDRingPaint::Arc(C,R,From,To,16);};
    switch(Icon)
    {
    case EIcon::Reroll:
        P.Stroke(Circle(At(10,10.5f),6.5f*S,30.f,320.f),W,Color);
        P.Stroke({At(16,2),At(16,7),At(11,7)},W,Color);
        break;
    case EIcon::Stash:
        P.Stroke({At(10,2),At(10,11)},W,Color);
        P.Stroke({At(6,7.5f),At(10,11.5f),At(14,7.5f)},W,Color);
        P.Stroke({At(3,12),At(3,17),At(17,17),At(17,12)},W,Color);
        break;
    case EIcon::Stack:
        P.Stroke(RectOf(FBox2D(At(7,2),At(19,17))),W,Color,true);
        P.Stroke({At(4,6),At(4,20),At(16,20)},W,Color);
        break;
    case EIcon::Tray:
        P.Stroke({At(2,9),At(5,2),At(17,2),At(20,9),At(20,18),At(2,18)},W,Color,true);
        P.Stroke({At(2,9),At(8,9),At(9,12),At(13,12),At(14,9),At(20,9)},W,Color);
        break;
    case EIcon::Radar:
    {
        P.Stroke({At(11,2),At(20,8.5f),At(16.6f,19),At(5.4f,19),At(2,8.5f)},W,Color,true);
        P.Fill({At(11,7),At(15.5f,10.3f),At(13.8f,15.5f),At(8.2f,15.5f),At(6.5f,10.3f)},Color);
        break;
    }
    case EIcon::Bag:
        P.Stroke({At(3,7),At(17,7),At(16,20),At(4,20)},W,Color,true);
        P.Stroke(Circle(At(10,6),3.f*S,-90.f,90.f),W,Color);
        P.Stroke({At(7,9),At(7,6)},W,Color);P.Stroke({At(13,9),At(13,6)},W,Color);
        break;
    case EIcon::Reset:
        P.Stroke(Circle(At(11,11),7.f*S,-150.f,170.f),W,Color);
        P.Stroke({At(5,1.5f),At(5,6.5f),At(10,6.5f)},W,Color);
        P.Fill({At(11,8),At(14.3f,10.4f),At(13,14.3f),At(9,14.3f),At(7.7f,10.4f)},Color);
        break;
    }
}

void AppendCubic(TArray<FVector2D>& Out,FVector2D P0,FVector2D P1,FVector2D P2,FVector2D P3,int32 Steps=8)
{
    if(Out.IsEmpty()){Out.Add(P0);}
    for(int32 Step=1;Step<=Steps;++Step)
    {
        const float T=float(Step)/float(Steps);
        const float U=1.f-T;
        Out.Add(P0*(U*U*U)+P1*(3.f*U*U*T)+P2*(3.f*U*T*T)+P3*(T*T*T));
    }
}

// Unified monochrome vector glyphs for the five stats (centred at Centre, spanning Size x Size).
void PaintStatGlyph(FPainter& P,FName StatId,int32 FallbackIndex,FVector2D Centre,float Size,const FLinearColor& Color)
{
    const float S=Size/24.f;
    const float W=FMath::Max(1.5f,2.1f*S);
    const auto At=[&](float X,float Y){return Centre+FVector2D(X*S,Y*S);};
    const int32 Kind=StatId==TEXT("stat_physique")?0
        :StatId==TEXT("stat_thick_skin")?1
        :StatId==TEXT("stat_strength")?2
        :StatId==TEXT("stat_brains")?3
        :StatId==TEXT("stat_agility")?4:FMath::Clamp(FallbackIndex,0,4);
    switch(Kind)
    {
    case 0: // 体格: crisp vitality heart
    {
        TArray<FVector2D> Heart;
        AppendCubic(Heart,At(0.f,9.2f),At(-2.8f,6.8f),At(-10.6f,2.2f),At(-10.6f,-3.0f),7);
        AppendCubic(Heart,At(-10.6f,-3.0f),At(-10.6f,-8.2f),At(-3.6f,-9.8f),At(0.f,-4.2f),7);
        AppendCubic(Heart,At(0.f,-4.2f),At(3.6f,-9.8f),At(10.6f,-8.2f),At(10.6f,-3.0f),7);
        AppendCubic(Heart,At(10.6f,-3.0f),At(10.6f,2.2f),At(2.8f,6.8f),At(0.f,9.2f),7);
        Heart.Pop(EAllowShrinking::No);
        P.Stroke(Heart,W,Color,true);
        break;
    }
    case 1: // 脸皮: bastion shield with vertical spine
    {
        TArray<FVector2D> Shield;
        Shield.Add(At(0.f,-10.4f));
        Shield.Add(At(9.4f,-6.6f));
        Shield.Add(At(9.4f,-.4f));
        AppendCubic(Shield,At(9.4f,-.4f),At(9.4f,5.2f),At(4.8f,8.8f),At(0.f,10.8f),6);
        AppendCubic(Shield,At(0.f,10.8f),At(-4.8f,8.8f),At(-9.4f,5.2f),At(-9.4f,-.4f),6);
        Shield.Add(At(-9.4f,-6.6f));
        P.Stroke(Shield,W,Color,true);
        P.Stroke({At(0.f,-5.4f),At(0.f,5.6f)},W*.9f,Color,false);
        break;
    }
    case 2: // 力道: diagonal strike blade
    {
        P.Stroke({At(-5.2f,2.0f),At(5.8f,-9.0f),At(10.2f,-10.2f),At(9.0f,-5.8f),At(-2.0f,5.2f)},W,Color,false);
        P.Stroke({At(-7.6f,-.2f),At(.2f,7.6f)},W,Color,false);
        P.Stroke({At(-3.6f,3.6f),At(-9.6f,9.6f)},W,Color,false);
        break;
    }
    case 3: // 脑力: symmetric neural crest
    {
        TArray<FVector2D> Brain;
        AppendCubic(Brain,At(0.f,-7.6f),At(-5.8f,-11.0f),At(-10.4f,-6.8f),At(-9.2f,-2.2f),6);
        AppendCubic(Brain,At(-9.2f,-2.2f),At(-12.2f,1.2f),At(-10.2f,7.4f),At(-5.4f,8.6f),6);
        AppendCubic(Brain,At(-5.4f,8.6f),At(-2.8f,9.8f),At(-1.0f,8.8f),At(0.f,7.4f),4);
        AppendCubic(Brain,At(0.f,7.4f),At(1.0f,8.8f),At(2.8f,9.8f),At(5.4f,8.6f),4);
        AppendCubic(Brain,At(5.4f,8.6f),At(10.2f,7.4f),At(12.2f,1.2f),At(9.2f,-2.2f),6);
        AppendCubic(Brain,At(9.2f,-2.2f),At(10.4f,-6.8f),At(5.8f,-11.0f),At(0.f,-7.6f),6);
        Brain.Pop(EAllowShrinking::No);
        P.Stroke(Brain,W*.95f,Color,true);
        P.Stroke({At(0.f,-7.4f),At(0.f,7.4f)},W*.85f,Color,false);
        P.Stroke({At(-8.2f,-2.0f),At(-3.2f,.8f)},W*.85f,Color,false);
        P.Stroke({At(8.2f,-2.0f),At(3.2f,.8f)},W*.85f,Color,false);
        break;
    }
    default: // 身手: twin kinetic chevrons
        P.Stroke({At(-9.4f,-7.2f),At(-1.4f,0.f),At(-9.4f,7.2f)},W,Color,false);
        P.Stroke({At(-.2f,-7.2f),At(7.8f,0.f),At(-.2f,7.2f)},W,Color,false);
        break;
    }
}
}

// ---- lifetime ------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> ULDWorkshop::RebuildWidget()
{
    if(!WidgetTree->RootWidget)
    {
        UCanvasPanel* Root=WidgetTree->ConstructWidget<UCanvasPanel>();
        Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        WidgetTree->RootWidget=Root;
        SetVisibility(ESlateVisibility::Collapsed);
    }
    return Super::RebuildWidget();
}
double ULDWorkshop::UiNow() const{return FPlatformTime::Seconds();}
bool ULDWorkshop::IsOpening() const
{
    const double Now=UiNow();
    return (IsOpen()&&OpenedAt>=0.&&Now-OpenedAt<OpenTime)||(BatchAt>=0.&&Now-BatchAt<DealTime+3*DealStagger)||IsRingAnimating();
}
bool ULDWorkshop::IsRingActive() const
{
    if(IsOpen()||!Latest.bShown||!Ring.bValid||Ring.Stats.IsEmpty()){return false;}
    if(bPinnedRing){return true;}
    if(const ALDPlayerController* PC=GetOwningPlayer<ALDPlayerController>())
    {
        const FKey Key=PC->BindingKey(TEXT("Details"));
        return Key.IsValid()&&PC->IsInputKeyDown(Key)&&!PC->IsWorldInputCaptured();
    }
    return Latest.bStatRing;
}
bool ULDWorkshop::IsRingAnimating() const
{
    if(IsOpen()){return false;}
    const double Now=UiNow();
    if(RingOpenLinear>0.f&&RingOpenLinear<1.f){return true;}
    if(RingHubConfirmAt>=0.&&Now-RingHubConfirmAt<RingConfirmTime){return true;}
    for(int32 Index=0;Index<Ring.Stats.Num();++Index)
    {
        if(RingHover.IsValidIndex(Index)&&RingHover[Index]>.005f&&RingHover[Index]<.995f){return true;}
        if(RingShownPoints.IsValidIndex(Index)&&!FMath::IsNearlyEqual(RingShownPoints[Index],float(ConfirmedStatPoints(Index)),.02f)){return true;}
        if(RingConfirmAt.IsValidIndex(Index)&&RingConfirmAt[Index]>=0.&&Now-RingConfirmAt[Index]<RingConfirmTime){return true;}
        if(RingKeystoneAt.IsValidIndex(Index)&&RingKeystoneAt[Index]>=0.&&Now-RingKeystoneAt[Index]<RingKeystoneTime){return true;}
    }
    return false;
}
int32 ULDWorkshop::ConfirmedStatPoints(int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)){return 0;}
    if(!View0.bValid){return Ring.Stats[Stat].Points;}
    const int32 Base=LDHUD::StatPointsOf(View0,Ring.Stats[Stat].Id);
    const int32 Acked=(RingAckRevision!=0&&View0.BuildRevision<RingAckRevision&&RingAckBonus.IsValidIndex(Stat))?RingAckBonus[Stat]:0;
    return FMath::Max(0,Base+Acked);
}
int32 ULDWorkshop::RingAllocateStep(int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)||Ring.Unspent<=0){return 1;}
    const FModifierKeysState Mods=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetModifierKeys():FModifierKeysState();
    const int32 Threshold=FMath::Max(1,Ring.Keystone);
    const int32 Current=Ring.Stats[Stat].Points;
    if(Mods.IsControlDown())
    {
        const int32 Needed=Threshold>Current?Threshold-Current:1;
        return int32(FMath::Min<int64>(Ring.Unspent,Needed));
    }
    if(Mods.IsShiftDown()){return int32(FMath::Min<int64>(Ring.Unspent,RingBurst));}
    return 1;
}
float ULDWorkshop::OpenAmount() const
{
    // The page fades in; it closes at once (the world under it is what the player wants back).
    if(!IsOpen()){return 0.f;}
    const float T=OpenedAt<0.?1.f:FMath::Clamp(float((UiNow()-OpenedAt)/OpenTime),0.f,1.f);
    return 1.f-FMath::Square(1.f-T);
}
void ULDWorkshop::Tell(const FString& Text) const{if(!Text.IsEmpty()&&Notify){Notify(Text);}}
void ULDWorkshop::ApplyTextScale(float Scale){TextScale=FMath::Clamp(Scale,.5f,2.f);}
void ULDWorkshop::AllocationApplied(const FLDBuildReceipt& Receipt)
{
    LDWidgets::PlayCue(this,ELDAudioCue::UIAddPoint);
    const double Now=UiNow();
    RingHubConfirmAt=Now;
    const int32 Count=Ring.Stats.Num();
    if(Count<=0||Receipt.PointsSpent.Num()!=Count){return;}
    RingConfirmAt.SetNum(Count);
    RingKeystoneAt.SetNum(Count);
    RingAckBonus.SetNumZeroed(Count);
    if(Receipt.Header.Revisions.bHasBuild&&Receipt.Header.Revisions.BuildRevision>View0.BuildRevision)
    {
        RingAckRevision=FMath::Max<uint64>(RingAckRevision,Receipt.Header.Revisions.BuildRevision);
        for(int32 Stat=0;Stat<Count;++Stat){RingAckBonus[Stat]+=int32(Receipt.PointsSpent[Stat]);}
    }
    const int32 Threshold=FMath::Max(1,Ring.Keystone);
    bool bUnlockedKeystone=false;
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        if(Receipt.PointsSpent[Stat]==0){continue;}
        RingConfirmAt[Stat]=Now;
        const uint8 Bit=uint8(1u<<Stat);
        if(Stat<8&&ConfirmedStatPoints(Stat)>=Threshold&&(RingKnownKeystones&Bit)==0)
        {
            RingKnownKeystones|=Bit;
            RingKeystoneAt[Stat]=Now;
            bUnlockedKeystone=true;
        }
    }
    if(bUnlockedKeystone){LDWidgets::PlayCue(this,ELDAudioCue::UIMedalFuse);}
}

void ULDWorkshop::Present(const FInput& Input,const FGeometry*)
{
    const EMode Previous=Mode;
    if(Input.Match!=RingStateMatch)
    {
        RingStateMatch=Input.Match;
        bRingLatched=false;RingAnchorRaw=FVector2D(-1.,-1.);RingOpenLinear=0.f;
        RingHover.Reset();RingShownPoints.Reset();RingConfirmAt.Reset();RingKeystoneAt.Reset();RingAckBonus.Reset();
        RingAckRevision=0;RingKnownKeystones=0;bRingPointsSeeded=false;RingHubConfirmAt=-1.;LastHoveredRingStat=INDEX_NONE;
    }
    // Points that arrive on the field fly from the own character to the chip: the earned total's rise, so an allocation in
    // the same view never hides a grant (a sale opens no flight: the page is open then).
    const int64 Earned=Input.Progression&&Input.Progression->bValid?LDWorldFeedback::PointsEarned(*Input.Progression):-1;
    if(Input.Match!=FlyMatch){FlyMatch=Input.Match;Flies.Reset();}
    else if(LastEarned>=0&&Earned>LastEarned&&Input.bShown&&Input.Mode==EMode::Closed)
    {
        Flies.Add({Earned-LastEarned,UiNow(),Input.OwnScreen});
    }
    LastEarned=Earned;
    Mode=Input.bShown?Input.Mode:EMode::Closed;
    if(Previous!=EMode::Open&&Mode==EMode::Open)
    {
        OpenedAt=UiNow();LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopOpen);
        bRingLatched=false;RingOpenLinear=0.f;
        // The board opens on the batches when one waits, else as it was left.
        if(View0.bValid&&(View0.bHasCardOffer||!View0.BankedOffers.IsEmpty())){OpenSection=ESection::Batches;}
    }
    if(Previous==EMode::Open&&Mode!=EMode::Open)
    {
        Selected=NAME_None;PickerHost=INDEX_NONE;Marked.Reset();
        LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);
    }
    Latest=Input;
    Latest.bStatRing|=bPinnedRing;
    if(Input.Progression){if(!LDHUD::SameProgression(View0,*Input.Progression)){View0=*Input.Progression;}}
    else if(View0.bValid){View0=FLDProgressionView();}
    if(RingAckRevision!=0&&View0.bValid&&View0.BuildRevision>=RingAckRevision)
    {
        RingAckRevision=0;
        for(int32& Bonus:RingAckBonus){Bonus=0;}
    }
    Rebuild();
    if(Ring.bValid&&!Ring.Stats.IsEmpty())
    {
        const int32 Count=Ring.Stats.Num();
        const int32 Threshold=FMath::Max(1,Ring.Keystone);
        const int32 OldHover=RingHover.Num(),OldConfirm=RingConfirmAt.Num(),OldKeystone=RingKeystoneAt.Num();
        RingHover.SetNumZeroed(Count);
        RingConfirmAt.SetNum(Count);for(int32 Index=OldConfirm;Index<Count;++Index){RingConfirmAt[Index]=-1.;}
        RingKeystoneAt.SetNum(Count);for(int32 Index=OldKeystone;Index<Count;++Index){RingKeystoneAt[Index]=-1.;}
        RingAckBonus.SetNumZeroed(Count);
        if(!bRingPointsSeeded||RingShownPoints.Num()!=Count||OldHover!=Count)
        {
            RingShownPoints.SetNum(Count);
            RingKnownKeystones=0;
            for(int32 Stat=0;Stat<Count;++Stat)
            {
                const int32 Confirmed=ConfirmedStatPoints(Stat);
                RingShownPoints[Stat]=float(Confirmed);
                if(Stat<8&&Confirmed>=Threshold){RingKnownKeystones|=uint8(1u<<Stat);}
            }
            bRingPointsSeeded=true;
        }
        else
        {
            const double Now=UiNow();
            for(int32 Stat=0;Stat<Count&&Stat<8;++Stat)
            {
                const uint8 Bit=uint8(1u<<Stat);
                const int32 Confirmed=ConfirmedStatPoints(Stat);
                if(Confirmed>=Threshold&&(RingKnownKeystones&Bit)==0)
                {
                    RingKnownKeystones|=Bit;
                    RingKeystoneAt[Stat]=Now;
                }
                else if(Confirmed<Threshold)
                {
                    RingKnownKeystones&=uint8(~Bit);
                }
            }
        }
    }
    bWantShown=Input.bShown&&Ring.bValid;
    ApplyVisibility();
}
void ULDWorkshop::ApplyVisibility()
{
    const ESlateVisibility Wanted=!bWantShown?ESlateVisibility::Collapsed:bTakesPointer?ESlateVisibility::Visible:ESlateVisibility::HitTestInvisible;
    if(GetVisibility()!=Wanted){SetVisibility(Wanted);}
}
void ULDWorkshop::Rebuild()
{
    FInputs In;
    In.Progression=&View0;In.Storage=&StorageView;In.Content=Latest.Content;In.Attributes=&Latest.Attributes;
    In.Stats=Latest.Stats;In.Keys=Latest.Keys;In.DashKey=Latest.DashKey;In.RestIndex=Latest.RestIndex;
    In.Unspent=StatBar.IsValid()&&View0.bValid?StatBar->EffectiveUnspent():FMath::Max<int64>(0,View0.UnspentPoints);
    if(StatBar.IsValid()&&Latest.Content)
    {
        const int32 Count=Latest.Content->StatsInDesignOrder().Num();
        for(int32 Index=0;Index<Count;++Index){In.Points.Add(StatBar->EffectivePoints(Index));}
    }
    // The model is a pure function of these inputs: an unchanged sample keeps the last one. The library's own model follows
    // the view, the catalog and its unseen marks, so the marks stand in for it.
    const LDHUD::FStorageView* Library=Storage.IsValid()?&Storage->Model():nullptr;
    bool bSame=ModelKey.bBuilt&&ModelKey.Content==In.Content&&ModelKey.RestIndex==In.RestIndex&&ModelKey.Unspent==In.Unspent
        &&ModelKey.bOwnStorage==(Library==nullptr)&&ModelKey.Points==In.Points&&ModelKey.Stats==In.Stats&&ModelKey.Keys==In.Keys
        &&ModelKey.DashKey==In.DashKey&&LDHUD::SameAttributes(ModelKey.Attributes,Latest.Attributes)&&LDHUD::SameProgression(ModelKey.View,View0);
    if(bSame&&Library)
    {
        bSame=Library->Stored.Num()==ModelKey.StoredCards.Num();
        for(int32 Index=0;bSame&&Index<Library->Stored.Num();++Index)
        {bSame=Library->Stored[Index].Card==ModelKey.StoredCards[Index]&&Library->Stored[Index].bFresh==ModelKey.StoredFresh[Index];}
    }
    if(bSame){return;}
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_BuildModel);
        StorageView=Library?*Library:LDHUD::CardStorage(View0,Latest.Content);
        Ring=Build(In);
        ++ModelSerial;
        ModelKey.bBuilt=true;ModelKey.View=View0;ModelKey.Content=In.Content;ModelKey.Attributes=Latest.Attributes;ModelKey.Stats=In.Stats;
        ModelKey.Keys=In.Keys;ModelKey.DashKey=In.DashKey;ModelKey.Points=In.Points;ModelKey.Unspent=In.Unspent;ModelKey.RestIndex=In.RestIndex;
        ModelKey.bOwnStorage=Library==nullptr;
        ModelKey.StoredCards.Reset();ModelKey.StoredFresh.Reset();
        if(Library){for(const LDHUD::FStoredView& Each:Library->Stored){ModelKey.StoredCards.Add(Each.Card);ModelKey.StoredFresh.Add(Each.bFresh);}}
    }
    // A selection the view no longer holds is dropped (taken or consumed elsewhere).
    if(!Selected.IsNone()&&!Ring.Hand.ContainsByPredicate([this](const FCard& Card){return Card.Key==Selected;})){Selected=NAME_None;}
    Marked.RemoveAll([this](FName Key){return !Ring.Hand.ContainsByPredicate([Key](const FCard& Card){return Card.Keys.Contains(Key);});});
    // The shown order: the queue's order, then the stashed batches in the order they were stashed. A batch that left forgets
    // its stash and its fold.
    Stashed.RemoveAll([this](const FGuid& Id){return !Ring.Batches.ContainsByPredicate([&Id](const FBatch& Batch){return Batch.Offer==Id;});});
    for(auto It=Folded.CreateIterator();It;++It)
    {
        const FGuid Id=It.Key();
        if(!Ring.Batches.ContainsByPredicate([&Id](const FBatch& Batch){return Batch.Offer==Id;})){It.RemoveCurrent();}
    }
    Shown.Reset();
    for(int32 Index=0;Index<Ring.Batches.Num();++Index){if(!Stashed.Contains(Ring.Batches[Index].Offer)){Shown.Add(Index);}}
    for(const FGuid& Id:Stashed){Shown.Add(Ring.Batches.IndexOfByPredicate([&Id](const FBatch& Batch){return Batch.Offer==Id;}));}
    // The deal plays whenever a batch comes or goes.
    uint32 Key=uint32(Ring.Batches.Num());
    for(const FBatch& Batch:Ring.Batches){Key=HashCombine(Key,GetTypeHash(Batch.Offer));}
    if(Key!=BatchKey)
    {
        const bool bMore=Ring.Batches.Num()>0;
        BatchKey=Key;BatchAt=bMore?UiNow():-1.;
        if(bMore&&IsOpen()){LDWidgets::PlayCue(this,ELDAudioCue::UIOfferDeal);}
    }
}
bool ULDWorkshop::IsExpanded(int32 ShownIndex) const
{
    const FBatch* Batch=BatchOf(ShownIndex);
    if(!Batch){return false;}
    if(const bool* Choice=Folded.Find(Batch->Offer)){return *Choice;}
    // The first shown batch is open unless it was stashed.
    return ShownIndex==0&&!Stashed.Contains(Batch->Offer);
}
const FBatch* ULDWorkshop::BatchOf(int32 ShownIndex) const
{
    return Shown.IsValidIndex(ShownIndex)&&Ring.Batches.IsValidIndex(Shown[ShownIndex])?&Ring.Batches[Shown[ShownIndex]]:nullptr;
}
const FOption* ULDWorkshop::OptionOf(const FHit& Hit) const
{
    const FBatch* Batch=Hit.Kind==EHit::Option?BatchOf(Hit.Host):nullptr;
    return Batch&&Batch->Options.IsValidIndex(Hit.Index)?&Batch->Options[Hit.Index]:nullptr;
}

// ---- layout --------------------------------------------------------------------------------------------------------------

void ULDWorkshop::ComputeLayout(const FGeometry& Geometry)
{
    FLayout& L=Layout;
    // The row preview reads the last frame's parts (the row under a dragged card).
    const FRowPreview RowPreview=PreviewOf();
    L.Boxes.Reset();L.Rows.Reset();L.Batches.Reset();
    L.Card=FBox2D(ForceInit);L.Left=FBox2D(ForceInit);L.Right=FBox2D(ForceInit);L.LibraryHead=FBox2D(ForceInit);L.ShopHead=FBox2D(ForceInit);
    L.Chip=FBox2D(ForceInit);L.RingInner=0.f;L.RingOuter=0.f;L.RingCallout=FBox2D(ForceInit);L.Rules.Reset();L.Groups.Reset();
    L.Size=Geometry.GetLocalSize();
    if(L.Size.X<2.||L.Size.Y<2.){L.Size=FVector2D(1920.,1080.);}
    L.K=FMath::Max(.01f,Geometry.Scale);
    const FScale S=ScaleFor(float(L.Size.Y)*L.K,TextScale);
    L.U=S.Layout/L.K;L.F=S.Text/L.K;
    const float U=L.U,F=L.F;
    L.Band=Latest.Band.Right>Latest.Band.Left&&Latest.Band.Bottom>Latest.Band.Top
        ?FBox2D(Geometry.AbsoluteToLocal(FVector2D(Latest.Band.Left,Latest.Band.Top)),Geometry.AbsoluteToLocal(FVector2D(Latest.Band.Right,Latest.Band.Bottom)))
        :FBox2D(ForceInit);
    const auto Add=[&L](EHit Kind,int32 Host,int32 Index,const FBox2D& Box){FBoxHit& Each=L.Boxes.AddDefaulted_GetRef();Each.Hit={Kind,Host,Index};Each.Box=Box;};
    if(!Ring.bValid){return;}
    // The field: the chip right of the band and, while the ring key is held, the cursor-centric five-stat marking menu.
    {
        const float X0=L.Band.bIsValid?float(L.Band.Max.X)+14.f*U:1446.f*U;
        const float Y0=float(L.Size.Y)-105.f*U;
        float W=0.f;
        if(Ring.Unspent>0)
        {
            W+=24.f*F+WidthOf(FString::Printf(TEXT("◆%lld"),Ring.Unspent),Face(EFace::Figure,30.f,F));
            W+=16.f*F+WidthOf(RingKeyLabel(Latest.StatKey),Face(EFace::Bold,20.f,F));
        }
        if(!Ring.Batches.IsEmpty()){W+=36.f*F+22.f*F+WidthOf(FString::FromInt(Ring.Batches.Num()),Face(EFace::Figure,30.f,F));}
        L.Chip=FBox2D(FVector2D(X0,Y0),FVector2D(X0+FMath::Max(W,1.f),Y0+48.f*U));
        if(!IsOpen()&&W>0.f){Add(EHit::Chip,INDEX_NONE,INDEX_NONE,L.Chip);}
        const bool bRing=IsRingActive();
        if(bRing&&!bRingLatched)
        {
            bRingLatched=true;
            if(PinnedRingOrigin.X>=0.&&PinnedRingOrigin.Y>=0.)
            {
                RingAnchorRaw=PinnedRingOrigin;
            }
            else if(bPinnedRing)
            {
                // Offscreen probe showcase: offset beside the centre character so both body and radial menu read cleanly.
                RingAnchorRaw=FVector2D(L.Size.X*.62,L.Size.Y*.47);
            }
            else if(FSlateApplication::IsInitialized())
            {
                const FVector2D Pointer=Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
                if(Pointer.X>=0.&&Pointer.Y>=0.&&Pointer.X<=L.Size.X&&Pointer.Y<=L.Size.Y)
                {
                    if(RingOpenLinear<=.15f||RingAnchorRaw.X<0.||FVector2D::Distance(Pointer,RingAnchorRaw)>48.f*U)
                    {
                        RingAnchorRaw=Pointer;
                    }
                }
                else{RingAnchorRaw=L.Size*.5;}
            }
            else{RingAnchorRaw=L.Size*.5;}
        }
        else if(!bRing)
        {
            bRingLatched=false;
        }
        if(!IsOpen()&&(bRing||RingOpenLinear>0.f)&&!Ring.Stats.IsEmpty())
        {
            const FVector2D Raw=RingAnchorRaw.X>=0.?RingAnchorRaw:L.Size*.5;
            const float Pad=(RingOuter+RingEdgePad)*U;
            L.RingCentre=FVector2D(
                FMath::Clamp(float(Raw.X),Pad,FMath::Max(Pad,float(L.Size.X)-Pad)),
                FMath::Clamp(float(Raw.Y),Pad,FMath::Max(Pad,float(L.Size.Y)-Pad)));
            if(bRing)
            {
                L.RingInner=RingInner*U;L.RingOuter=RingOuter*U;
                const float Step=360.f/Ring.Stats.Num();
                for(int32 Stat=0;Stat<Ring.Stats.Num();++Stat)
                {
                    FBox2D Bounds(ForceInit);
                    for(const float Radius:{L.RingInner,L.RingOuter})
                    {
                        for(const FVector2D& At:LDRingPaint::Arc(L.RingCentre,Radius,Stat*Step-Step*.5f,Stat*Step+Step*.5f,12)){Bounds+=At;}
                    }
                    Add(EHit::Stat,INDEX_NONE,Stat,Bounds);
                }
            }
        }
    }
    if(!IsOpen()){LayoutCard();return;}
    // The bottom the wings stop at: above the HUD band.
    const float Floor=(L.Band.bIsValid?float(L.Band.Min.Y):float(L.Size.Y)-150.f*U)-12.f*U;
    // The left wing: the five stat cells, then the table.
    const float LX=WingEdge*U,LW=WingWidth*U;
    {
        const auto RowHeight=[&](int32 HostIndex)
        {
            const FHost& Host=Ring.Hosts[HostIndex];
            if(HostIndex>=1&&HostIndex<=3)
            {
                if(Host.bLocked||Host.Active.IsNone()){return LockedRow;}
                int32 Tiles=0;for(const FCard& Card:Host.Cards){Tiles+=Card.Copies;}
                if(RuleAfter(Host)!=INDEX_NONE){++Tiles;}
                if(RowPreview.Host==HostIndex&&RowPreview.Slot&&RowPreview.Slot->Fit==LDHUD::ECraftFit::Fits){++Tiles;}
                const int32 Lines=FMath::Max(1,FMath::DivideAndRoundUp(Tiles,5));
                return FMath::Max(SkillRow,48.f+Lines*CardPitch+4.f)+(PickerHost==HostIndex?StripHeight:0.f);
            }
            int32 Tiles=0;for(const FCard& Card:Host.Cards){Tiles+=Card.Copies;}
            return FMath::Max(BodyRow,12.f+FMath::Max(1,FMath::DivideAndRoundUp(Tiles,8))*CardPitch+4.f);
        };
        float Table=0.f;
        for(const int32 HostIndex:{1,2,3,0}){if(Ring.Hosts.IsValidIndex(HostIndex)){Table+=(RowHeight(HostIndex)+RowGap)*U;}}
        float Y=TableTop*U;
        // The stat strip keeps its place above the table; a tall table shrinks it to the glyph, the points and the line.
        if(!Ring.Stats.IsEmpty())
        {
            const int32 Count=Ring.Stats.Num();
            const float H=(Y+(StatCell+RowGap)*U+Table>Floor+RowGap*U?StatCellCompact:StatCell)*U;
            const float W=(LW-(Count-1)*WorkshopStatGap*U)/Count;
            for(int32 Stat=0;Stat<Count;++Stat){Add(EHit::Stat,INDEX_NONE,Stat,BoxAt(FVector2D(LX+Stat*(W+WorkshopStatGap*U),Y),FVector2D(W,H)));}
            Y+=H+RowGap*U;
        }
        L.Rows.Init(FBox2D(ForceInit),Ring.Hosts.Num());
        for(const int32 HostIndex:{1,2,3,0})
        {
            if(!Ring.Hosts.IsValidIndex(HostIndex)){continue;}
            const FHost& Host=Ring.Hosts[HostIndex];
            const float H=RowHeight(HostIndex);
            const FBox2D Row(FVector2D(LX,Y),FVector2D(LX+LW,Y+H*U));
            L.Rows[HostIndex]=Row;
            Add(EHit::Row,HostIndex,INDEX_NONE,Row);
            // Its cards, one tile per copy, five to a line (eight on the body row).
            if(!Host.bLocked)
            {
                const int32 PerLine=HostIndex==0?8:5;
                const float Top=Y+(HostIndex==0?12.f:48.f)*U;
                const auto TileAt=[&](int32 Place){return BoxAt(FVector2D(LX+(68.f+(Place%PerLine)*CardPitch)*U,Top+(Place/PerLine)*CardPitch*U),FVector2D(CardSize,CardSize)*U);};
                // The element cards, the rule (one place), then the other cards.
                const int32 Rule=HostIndex==0?INDEX_NONE:RuleAfter(Host);
                int32 Place=0;
                for(int32 Index=0;Index<Host.Cards.Num();++Index)
                {
                    for(int32 Copy=0;Copy<Host.Cards[Index].Copies;++Copy,++Place)
                    {
                        if(Place==Rule){L.Rules.Add(TileAt(Place));++Place;}
                        Add(EHit::Installed,HostIndex,Index,TileAt(Place));
                    }
                }
            }
            // The open delivery strip: four tiles under the cards.
            if(PickerHost==HostIndex)
            {
                if(const LDHUD::FDeliveryPicker* Picker=PickerOf(HostIndex))
                {
                    for(int32 Index=0;Index<Picker->Options.Num();++Index)
                    {
                        Add(EHit::Delivery,HostIndex,Index,BoxAt(FVector2D(LX+(68.f+Index*56.f)*U,Row.Max.Y-58.f*U),FVector2D(48.f,48.f)*U));
                    }
                }
            }
            Y+=(H+RowGap)*U;
        }
        L.Left=FBox2D(FVector2D(LX,HeadTop*U),FVector2D(LX+LW,Y));
        // The respec at the header's right end, beside the unspent points.
        Add(EHit::Respec,INDEX_NONE,INDEX_NONE,BoxAt(FVector2D(LX+LW-40.f*U,(HeadTop+5.f)*U),FVector2D(40.f,30.f)*U));
    }
    // The right wing: the batches, the library and the shop, stacked; what does not fit folds to its header line.
    const float RX=float(L.Size.X)-(WingEdge+WingWidth)*U,RW=WingWidth*U;
    {
        float Y=HeadTop*U;
        const auto Buttons=[&](const FBox2D& Plate,int32 ShownIndex,bool bOpen)
        {
            const float BY=Plate.Min.Y+(bOpen?6.f:11.f)*U;
            const float RerollW=22.f*U+20.f*F+WidthOf(FString::FromInt(Ring.Rerolls),Face(EFace::Figure,19.f,F));
            const FBox2D Stash(FVector2D(Plate.Max.X-10.f*U-42.f*U,BY),FVector2D(Plate.Max.X-10.f*U,BY+30.f*U));
            const FBox2D Reroll(FVector2D(Stash.Min.X-6.f*U-RerollW,BY),FVector2D(Stash.Min.X-6.f*U,BY+30.f*U));
            Add(EHit::Stash,ShownIndex,INDEX_NONE,Stash);
            Add(EHit::Reroll,ShownIndex,INDEX_NONE,Reroll);
        };
        TArray<bool> Open;
        for(int32 Index=0;Index<Shown.Num();++Index){Open.Add(IsExpanded(Index));}
        const bool bLibrary=!Ring.Hand.IsEmpty(),bShop=Ring.bShop;
        bLibraryShown=bLibrary&&bLibraryOpen;
        bShopShown=bShop&&bShopOpen;
        const int32 ShopLines=FMath::DivideAndRoundUp(Ring.Shop.Num(),ShopColumns);
        const auto Fits=[&]
        {
            float H=0.f;
            for(const bool bOpen:Open){H+=(bOpen?OpenBatch:FoldedBatch)+BatchGap;}
            if(bLibrary){H+=SectionGap+SectionHead+(bLibraryShown?4.f+LibraryHeight(Ring.Hand):0.f);}
            if(bShop){H+=SectionGap+SectionHead+(bShopShown?4.f+ShopLines*(ShopRow+ShopGap):0.f);}
            return Y+H*U<=Floor;
        };
        // Zero scroll: the section opened last keeps its room; the others fold first (the open batches from the last).
        const auto FoldBatches=[&]{for(int32 Index=Open.Num()-1;Index>0&&!Fits();--Index){Open[Index]=false;}};
        const auto FoldLibrary=[&]{if(!Fits()){bLibraryShown=false;}};
        const auto FoldShop=[&]{if(!Fits()){bShopShown=false;}};
        switch(OpenSection)
        {
        case ESection::Library: FoldShop();FoldBatches();FoldLibrary();break;
        case ESection::Shop: FoldLibrary();FoldBatches();FoldShop();break;
        default: FoldLibrary();FoldShop();FoldBatches();break;
        }
        // The batches: the open ones as three cards, the folded ones as a line; each folds on its head.
        for(int32 Index=0;Index<Shown.Num();++Index)
        {
            const float H=(Open[Index]?OpenBatch:FoldedBatch)*U;
            if(Y+H>Floor){break;}
            const FBox2D Plate(FVector2D(RX,Y),FVector2D(RX+RW,Y+H));
            L.Batches.Add(Plate);
            const FBatch& Batch=*BatchOf(Index);
            // The head folds the batch; its buttons and options lie over it (the last laid out takes the pointer).
            Add(EHit::Batch,Index,INDEX_NONE,FBox2D(Plate.Min,FVector2D(Plate.Max.X,Plate.Min.Y+(Open[Index]?40.f:FoldedBatch)*U)));
            Buttons(Plate,Index,Open[Index]);
            for(int32 Option=0;Option<Batch.Options.Num()&&Option<3;++Option)
            {
                const FBox2D Cell=Open[Index]
                    ?BoxAt(FVector2D(RX+(8.f+Option*196.f)*U,Y+42.f*U),FVector2D(188.f,182.f)*U)
                    :BoxAt(FVector2D(RX+(150.f+Option*106.f)*U,Y+6.f*U),FVector2D(100.f,40.f)*U);
                Add(EHit::Option,Index,Option,Cell);
            }
            Y+=H+BatchGap*U;
        }
        // The library: its header (fold, count, and the outlet: sell the marked cards or trade three), then a grid by group.
        if(bLibrary)
        {
            Y+=(Shown.IsEmpty()?0.f:SectionGap-BatchGap)*U;
            L.LibraryHead=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+SectionHead*U));
            Add(EHit::Library,INDEX_NONE,INDEX_NONE,L.LibraryHead);
            if(bLibraryShown)
            {
                const float BW=124.f*U,BH=28.f*U,BY=Y+(SectionHead*U-BH)*.5f;
                Add(EHit::Trade,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-BW,BY),FVector2D(RX+RW,BY+BH)));
                Add(EHit::Sell,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-8.f*U-2.f*BW,BY),FVector2D(RX+RW-8.f*U-BW,BY+BH)));
            }
            Y+=SectionHead*U;
            if(bLibraryShown)
            {
                Y+=4.f*U;
                const float CellW=(RW-(LibraryColumns-1)*LibraryGap*U)/LibraryColumns,Pitch=(LibraryCell+LibraryGap)*U;
                int32 Column=0;
                for(int32 Index=0;Index<Ring.Hand.Num();++Index)
                {
                    const ECardGroup Group=Ring.Hand[Index].Group;
                    if(Index==0||Ring.Hand[Index-1].Group!=Group)
                    {
                        if(Column>0){Y+=Pitch;Column=0;}
                        FLayout::FGroupHead& Head=L.Groups.AddDefaulted_GetRef();
                        Head.Box=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+GroupHead*U));Head.Group=Group;
                        for(const FCard& Card:Ring.Hand){Head.Count+=Card.Group==Group?Card.Copies:0;}
                        Y+=GroupHead*U;
                    }
                    const FBox2D Cell=BoxAt(FVector2D(RX+Column*(CellW+LibraryGap*U),Y),FVector2D(CellW,LibraryCell*U));
                    Add(EHit::Hand,INDEX_NONE,Index,Cell);
                    Add(EHit::Mark,INDEX_NONE,Index,BoxAt(Cell.Min+FVector2D(4.f,4.f)*U,FVector2D(22.f,22.f)*U));
                    if(++Column==LibraryColumns){Column=0;Y+=Pitch;}
                }
                if(Column>0){Y+=Pitch;}
            }
        }
        // The shop: its header (fold, the refresh), then the shelf two to a line.
        if(bShop)
        {
            Y+=(SectionGap-(bLibraryShown?LibraryGap:0.f))*U;
            L.ShopHead=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+SectionHead*U));
            Add(EHit::ShopHead,INDEX_NONE,INDEX_NONE,L.ShopHead);
            if(bShopShown)
            {
                const float BW=26.f*U+18.f*F+WidthOf(FString::Printf(TEXT("◆%d"),Ring.RefreshPrice),Face(EFace::Figure,18.f,F)),BH=28.f*U;
                const float BY=Y+(SectionHead*U-BH)*.5f;
                Add(EHit::ShopRefresh,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-BW,BY),FVector2D(RX+RW,BY+BH)));
            }
            Y+=SectionHead*U;
            if(bShopShown)
            {
                Y+=4.f*U;
                const float CellW=(RW-(ShopColumns-1)*ShopGap*U)/ShopColumns;
                for(int32 Item=0;Item<Ring.Shop.Num();++Item)
                {
                    const FBox2D Cell=BoxAt(FVector2D(RX+(Item%ShopColumns)*(CellW+ShopGap*U),Y+(Item/ShopColumns)*(ShopRow+ShopGap)*U),FVector2D(CellW,ShopRow*U));
                    if(Cell.Max.Y>Floor){break;}
                    Add(EHit::Shop,INDEX_NONE,Item,Cell);
                }
                Y+=ShopLines*(ShopRow+ShopGap)*U;
            }
        }
        L.Right=FBox2D(FVector2D(RX,HeadTop*U),FVector2D(RX+RW,FMath::Max(Y,(HeadTop+SectionHead)*U)));
    }
    LayoutCard();
}
void ULDWorkshop::LayoutCard()
{
    FLayout& L=Layout;
    L.Card=FBox2D(ForceInit);
    L.RingCallout=FBox2D(ForceInit);
    const FHit Shown0=Focus();
    if(!IsOpen())
    {
        if(L.RingOuter>0.f&&Shown0.Kind==EHit::Stat&&Ring.Stats.IsValidIndex(Shown0.Index))
        {
            const float U=L.U,F=L.F;
            const FRingCallout Callout=BuildRingCallout(Shown0.Index);
            const FSlateFontInfo NameFont=Face(EFace::Bold,16.f,F);
            const FSlateFontInfo FigFont=Face(EFace::Figure,18.f,F);
            const FSlateFontInfo AmtFont=Face(EFace::Figure,23.f,F);
            const FSlateFontInfo LblFont=Face(EFace::Regular,14.f,F);
            const FSlateFontInfo KsFont=Face(EFace::Bold,13.f,F);
            const FSlateFontInfo RuleFont=Face(EFace::Regular,12.5f,F);
            float MaxW=WidthOf(Callout.StatName,NameFont)+8.f*U+WidthOf(Callout.FromPoints+Callout.ToPoints,FigFont);
            for(const FRingGainRow& Row:Callout.Gains)
            {
                MaxW=FMath::Max(MaxW,WidthOf(Row.Amount,AmtFont)+9.f*U+WidthOf(Row.Label,LblFont));
            }
            MaxW=FMath::Max(MaxW,WidthOf(Callout.KeystoneHead,KsFont));
            const TArray<FString> RuleLines=Callout.KeystoneRule.IsEmpty()?TArray<FString>():LDRingPaint::Wrap(Callout.KeystoneRule,RuleFont,CalloutRuleWrap*U,2);
            for(const FString& Line:RuleLines){MaxW=FMath::Max(MaxW,WidthOf(Line,RuleFont));}
            // The spine and its gap sit before the text: half a pad plus 12 px.
            const float W=FMath::Clamp(MaxW+(CalloutPadX*1.5f+12.f)*U,190.f*U,300.f*U);
            const float H=CalloutPadY*2.f*U+(CalloutHeadRow+Callout.Gains.Num()*CalloutGainRow+CalloutKsRow+RuleLines.Num()*CalloutRuleRow)*F
                +CalloutDivider*U;
            const int32 Count=FMath::Max(1,Ring.Stats.Num());
            const float Angle=Shown0.Index*(360.f/Count);
            const float Gap=34.f*U,Edge=12.f*U;
            const FVector2D Tip=LDRingPaint::Polar(L.RingCentre,L.RingOuter,Shown0.Index==0?24.f:Angle);
            const bool bPreferRight=Shown0.Index<=2;
            float X=bPreferRight?float(L.RingCentre.X)+L.RingOuter+Gap:float(L.RingCentre.X)-L.RingOuter-Gap-W;
            if(bPreferRight&&X+W>float(L.Size.X)-Edge){X=float(L.RingCentre.X)-L.RingOuter-Gap-W;}
            else if(!bPreferRight&&X<Edge){X=float(L.RingCentre.X)+L.RingOuter+Gap;}
            // The header row lines up with the petal it describes.
            float Y=Shown0.Index==0?float(L.RingCentre.Y)-L.RingOuter:float(Tip.Y)-(CalloutPadY*U+CalloutHeadRow*.5f*F);
            X=FMath::Clamp(X,Edge,FMath::Max(Edge,float(L.Size.X)-Edge-W));
            Y=FMath::Clamp(Y,Edge,FMath::Max(Edge,float(L.Size.Y)-Edge-H));
            L.RingCallout=FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+H));
        }
        return;
    }
    if(Shown0.IsNone()){return;}
    const FInfo Info=InfoOf(Shown0);
    if(Info.Name.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FBoxHit* Over=L.Boxes.FindByPredicate([&Shown0](const FBoxHit& Each){return Each.Hit==Shown0;});
    if(!Over){return;}
    // Its height: the name, the gain and cost lines (wrapped), the target and the numbers.
    const float W=HoverWidth*U,TextW=W-50.f*U;
    const FSlateFontInfo Body=Face(EFace::Regular,18.f,F);
    float H=16.f*U+30.f*F;
    for(const FString& Line:Info.Gains){H+=LDRingPaint::Wrap(Line,Body,TextW,3).Num()*25.f*F;}
    for(const FString& Line:Info.Costs){H+=LDRingPaint::Wrap(Line,Body,TextW,2).Num()*25.f*F;}
    if(!Info.Body.IsEmpty()){H+=LDRingPaint::Wrap(Info.Body,Body,TextW+18.f*U,5).Num()*25.f*F;}
    if(!Info.Target.IsEmpty()){H+=10.f*U+26.f*F;}
    if(!Info.Delta.IsEmpty()){H+=25.f*F;}
    if(!Info.Extra.IsEmpty()){H+=25.f*F;}
    H+=14.f*U;
    // Beside the hovered part, towards the centre: left of the right wing, right of the left wing.
    const bool bLeft=Over->Box.GetCenter().X<L.Size.X*.5;
    const float X=bLeft?float(L.Left.Max.X)+12.f*U:float(L.Right.Min.X)-8.f*U-W;
    const float Floor=(L.Band.bIsValid?float(L.Band.Min.Y):float(L.Size.Y))-8.f*U;
    const float Y=FMath::Clamp(float(Over->Box.Min.Y),8.f*U,FMath::Max(8.f*U,Floor-H));
    L.Card=FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+H));
}
ULDWorkshop::FHit ULDWorkshop::HitAt(FVector2D Local) const
{
    // The last laid out is on top: a tile over its row, a button over its plate.
    for(int32 Index=Layout.Boxes.Num()-1;Index>=0;--Index)
    {
        const FBoxHit& Each=Layout.Boxes[Index];
        if(!Each.Box.IsInsideOrOn(Local)){continue;}
        if(Each.Hit.Kind==EHit::Stat&&Layout.RingOuter>0.f&&RingStatAt(Local)!=Each.Hit.Index){continue;}
        return Each.Hit;
    }
    return FHit();
}
int32 ULDWorkshop::RingStatAt(FVector2D Local) const
{
    const FLayout& L=Layout;
    const FVector2D Off=Local-L.RingCentre;
    const float Radius=float(Off.Size());
    if(L.RingOuter<=0.f||Ring.Stats.IsEmpty()||Radius<L.RingInner||Radius>L.RingOuter){return INDEX_NONE;}
    // Clockwise from straight up, like LDRingPaint::Polar; wedge 0 is centred on straight up.
    const int32 Count=Ring.Stats.Num();
    const float Degrees=FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(float(Off.X),float(-Off.Y)))+360.f,360.f);
    const float Step=360.f/Count;
    const float Shifted=FMath::Fmod(Degrees+Step*.5f,360.f);
    const int32 Index=FMath::Min(int32(Shifted/Step),Count-1);
    const float LocalDeg=Shifted-Index*Step;
    // A 6-degree seam inside the 12-degree negative-space channel avoids diagonal border misclicks.
    if(LocalDeg<3.f||LocalDeg>Step-3.f){return INDEX_NONE;}
    return Index;
}
bool ULDWorkshop::IsHit(FVector2D Absolute) const
{
    if(!Ring.bValid||!Latest.bShown||!GetCachedWidget().IsValid()){return false;}
    return !HitAt(GetCachedGeometry().AbsoluteToLocal(Absolute)).IsNone();
}
TArray<FString> ULDWorkshop::LayoutProblems() const
{
    TArray<FString> Out;
    const FLayout& L=Layout;
    const FBox2D Screen(FVector2D::ZeroVector,L.Size);
    for(const FBoxHit& Each:L.Boxes)
    {
        if(!Screen.IsInsideOrOn(Each.Box.Min)||!Screen.IsInsideOrOn(Each.Box.Max))
        {Out.Add(FString::Printf(TEXT("part %d/%d/%d leaves the screen"),int32(Each.Hit.Kind),Each.Hit.Host,Each.Hit.Index));}
        if(IsOpen()&&L.Band.bIsValid&&Each.Hit.Kind!=EHit::Chip&&Touches(Each.Box,L.Band))
        {Out.Add(FString::Printf(TEXT("part %d/%d/%d reaches the HUD band"),int32(Each.Hit.Kind),Each.Hit.Host,Each.Hit.Index));}
    }
    if(!IsOpen()&&L.RingCallout.bIsValid)
    {
        if(!Screen.IsInsideOrOn(L.RingCallout.Min)||!Screen.IsInsideOrOn(L.RingCallout.Max))
        {Out.Add(TEXT("the ring callout leaves the screen"));}
        const FBox2D RingBounds(L.RingCentre-FVector2D(L.RingOuter,L.RingOuter),L.RingCentre+FVector2D(L.RingOuter,L.RingOuter));
        if(L.RingOuter>0.f&&Touches(L.RingCallout,RingBounds))
        {Out.Add(TEXT("the ring callout covers the ring"));}
    }
    if(IsOpen())
    {
        // The centre stays clear: the wings keep 680 design px between them.
        if(L.Left.bIsValid&&L.Right.bIsValid&&float(L.Right.Min.X-L.Left.Max.X)<600.f*L.U){Out.Add(TEXT("the wings close in on the centre"));}
        for(int32 A=0;A<L.Rows.Num();++A)
        {
            for(int32 B=A+1;B<L.Rows.Num();++B)
            {
                if(L.Rows[A].bIsValid&&L.Rows[B].bIsValid&&Touches(L.Rows[A],L.Rows[B])){Out.Add(FString::Printf(TEXT("rows %d and %d overlap"),A,B));}
            }
        }
        for(int32 A=0;A+1<L.Batches.Num();++A){if(Touches(L.Batches[A],L.Batches[A+1])){Out.Add(FString::Printf(TEXT("batches %d and %d overlap"),A,A+1));}}
        if(L.Batches.Num()<Shown.Num()){Out.Add(FString::Printf(TEXT("%d batches do not fit"),Shown.Num()-L.Batches.Num()));}
        if(L.Card.bIsValid)
        {
            if(!Screen.IsInsideOrOn(L.Card.Min)||!Screen.IsInsideOrOn(L.Card.Max)){Out.Add(TEXT("the hover card leaves the screen"));}
            const FHit Shown0=Focus();
            if(const FBoxHit* Over=L.Boxes.FindByPredicate([&Shown0](const FBoxHit& Each){return Each.Hit==Shown0;}))
            {
                if(Touches(L.Card,Over->Box)){Out.Add(TEXT("the hover card covers the hovered part"));}
            }
            if(Touches(L.Card,L.Left)||Touches(L.Card,L.Right)){Out.Add(TEXT("the hover card covers a wing"));}
        }
    }
    return Out;
}

void ULDWorkshop::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    Super::NativeTick(Geometry,DeltaSeconds);
    const float Dt=FMath::Clamp(DeltaSeconds,0.f,.05f);
    const bool bRing=IsRingActive();
    if(bRing){RingOpenLinear=FMath::Min(1.f,RingOpenLinear+Dt/float(RingOpenTime));}
    else if(RingOpenLinear>0.f){RingOpenLinear=FMath::Max(0.f,RingOpenLinear-Dt/float(RingCloseTime));}
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_Layout);
        ComputeLayout(Geometry);
    }
    FHit Next;
    if(FSlateApplication::IsInitialized()&&Ring.bValid)
    {
        const FVector2D Pointer=Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
        if(Pointer.X>=0.&&Pointer.Y>=0.&&Pointer.X<=Layout.Size.X&&Pointer.Y<=Layout.Size.Y){Next=HitAt(Pointer);}
    }
    if(!(Next==Hovered)){Hovered=Next;LayoutCard();}
    else if(!IsOpen()&&bRing&&Focus().Kind==EHit::Stat){LayoutCard();}
    const FHit Shown0=Focus();
    const int32 FocusedRingStat=(!IsOpen()&&bRing&&Shown0.Kind==EHit::Stat)?Shown0.Index:INDEX_NONE;
    if(bRing)
    {
        if(FocusedRingStat!=LastHoveredRingStat)
        {
            const double Now=UiNow();
            if(FocusedRingStat!=INDEX_NONE&&!bPinnedRing&&(LastRingHoverCueAt<0.||Now-LastRingHoverCueAt>=.045))
            {
                LastRingHoverCueAt=Now;
                LDWidgets::PlayCue(this,ELDAudioCue::UIHover);
            }
            LastHoveredRingStat=FocusedRingStat;
        }
    }
    else{LastHoveredRingStat=INDEX_NONE;}
    if(!IsOpen()&&!Ring.Stats.IsEmpty())
    {
        const int32 Count=Ring.Stats.Num();
        RingHover.SetNumZeroed(Count);
        RingShownPoints.SetNumZeroed(Count);
        const float HoverAlpha=1.f-FMath::Exp(-Dt/.048f);
        const float PointAlpha=1.f-FMath::Exp(-Dt/.060f);
        for(int32 Stat=0;Stat<Count;++Stat)
        {
            const float TargetHover=FocusedRingStat==Stat?1.f:0.f;
            RingHover[Stat]=FMath::Lerp(RingHover[Stat],TargetHover,HoverAlpha);
            if(FMath::Abs(RingHover[Stat]-TargetHover)<.004f){RingHover[Stat]=TargetHover;}
            const float TargetPoints=float(ConfirmedStatPoints(Stat));
            RingShownPoints[Stat]=FMath::Lerp(RingShownPoints[Stat],TargetPoints,PointAlpha);
            if(FMath::Abs(RingShownPoints[Stat]-TargetPoints)<.01f){RingShownPoints[Stat]=TargetPoints;}
        }
    }
    Flies.RemoveAll([Now=UiNow()](const FFly& Each){return Now-Each.At>FlyTime+FlashTime;});
    bTakesPointer=!Next.IsNone()||!Selected.IsNone();
    ApplyVisibility();
    // A library card looked at loses its 新 mark.
    if(Shown0.Kind==EHit::Hand&&Ring.Hand.IsValidIndex(Shown0.Index)&&Ring.Hand[Shown0.Index].bFresh&&Storage.IsValid())
    {Storage->MarkSeen(Ring.Hand[Shown0.Index].Key);}
}

// ---- input ---------------------------------------------------------------------------------------------------------------

void ULDWorkshop::PinHover(EHit Kind,int32 Host,int32 Index){Pinned=Kind==EHit::None?FHit():FHit{Kind,Host,Index};}
bool ULDWorkshop::SelectHand(int32 Index)
{
    if(!Ring.Hand.IsValidIndex(Index)){Selected=NAME_None;return false;}
    Selected=Ring.Hand[Index].Key;return true;
}
void ULDWorkshop::ShowSection(ESection Next)
{
    OpenSection=Next;
    if(Next==ESection::Library){bLibraryOpen=true;}
    if(Next==ESection::Shop){bShopOpen=true;}
}
void ULDWorkshop::ExpandBatch(int32 ShownIndex,bool bOpen){if(const FBatch* Batch=BatchOf(ShownIndex)){Folded.Add(Batch->Offer,bOpen);}}
void ULDWorkshop::PinDrag(int32 ShownIndex,int32 Option,int32 OverHost)
{
    if(ShownIndex==INDEX_NONE){bDragging=false;DraggedOption=FHit();PinnedOver=INDEX_NONE;return;}
    bDragging=true;DraggedOption=FHit{EHit::Option,ShownIndex,Option};PinnedOver=OverHost;
}
const FCard* ULDWorkshop::SelectedCard() const
{
    if(Selected.IsNone()){return nullptr;}
    if(const FCard* Held=Ring.Hand.FindByPredicate([this](const FCard& Card){return Card.Key==Selected;})){return Held;}
    for(const FHost& Host:Ring.Hosts)
    {
        if(const FCard* Held=Host.Cards.FindByPredicate([this](const FCard& Card){return Card.Keys.Contains(Selected);})){return Held;}
    }
    return nullptr;
}
const LDHUD::FDeliveryPicker* ULDWorkshop::PickerOf(int32 HostIndex) const
{
    if(HostIndex<1||HostIndex>3||!Latest.Content){return nullptr;}
    if(PickerMemo!=ModelSerial||Pickers.Num()!=3)
    {
        PickerMemo=ModelSerial;Pickers.Reset();
        for(uint8 PickSlot=0;PickSlot<3;++PickSlot){Pickers.Add(LDHUD::DeliveryPicker(View0,Latest.Content,PickSlot,Latest.Keys));}
    }
    return &Pickers[HostIndex-1];
}
const LDHUD::FCraftSlotPreview* ULDWorkshop::PreviewOn(FName Card,int32 HostIndex) const
{
    if(Card.IsNone()||HostIndex<1||HostIndex>3||!Latest.Content){return nullptr;}
    if(PreviewMemoCard!=Card||PreviewMemoModel!=ModelSerial)
    {
        PreviewMemoCard=Card;PreviewMemoModel=ModelSerial;
        PreviewMemo=LDHUD::CraftPreview(Card,View0,Latest.Content,Latest.Stats,Latest.Keys);
    }
    if(!PreviewMemo.bBuild){return nullptr;}
    return PreviewMemo.Slots.FindByPredicate([HostIndex](const LDHUD::FCraftSlotPreview& Row){return Row.Slot==uint8(HostIndex-1);});
}
uint8 ULDWorkshop::HeldTargets(FName& OutDefinition) const
{
    OutDefinition=NAME_None;
    ELDCardForm Form=ELDCardForm::Count;
    bool bNew=false;
    if(const FCard* Held=SelectedCard())
    {
        Form=Held->Form;OutDefinition=Held->Definition;
        bNew=Ring.Hand.ContainsByPredicate([this](const FCard& Card){return Card.Key==Selected;});
    }
    else if(const FOption* Option=OptionOf(DraggedOption)){Form=Option->Form;OutDefinition=Option->Id;bNew=true;}
    if(Form==ELDCardForm::Count){return 0;}
    if(HostFormOf(Form)!=ELDCardForm::Skill){return 1u<<0;}
    // A build card not yet installed lights only the rows its preview admits; an installed one moving keeps its capacity.
    if(FitMemoCard!=OutDefinition||FitMemoModel!=ModelSerial)
    {
        FitMemoCard=OutDefinition;FitMemoModel=ModelSerial;FitMemoRows=0;
        for(int32 HostIndex=1;HostIndex<=3;++HostIndex)
        {
            const LDHUD::FCraftSlotPreview* Row=PreviewOn(OutDefinition,HostIndex);
            const bool bTakes=Ring.Hosts.IsValidIndex(HostIndex)&&!Ring.Hosts[HostIndex].Active.IsNone()&&(!bNew||(Row&&Row->Fit==LDHUD::ECraftFit::Fits));
            if(bTakes){FitMemoRows|=uint8(1u<<HostIndex);}
        }
    }
    return FitMemoRows;
}
ULDWorkshop::FRowPreview ULDWorkshop::PreviewOf() const
{
    FRowPreview Out;
    if(!IsOpen()){return Out;}
    // What is held or hovered: a dragged option, a selected library card, a hovered option or library card.
    const FHit Shown0=Focus();
    const FOption* Option=bDragging?OptionOf(DraggedOption):nullptr;
    const FCard* Card=nullptr;
    if(!Option&&!Selected.IsNone()){Card=Ring.Hand.FindByPredicate([this](const FCard& Each){return Each.Key==Selected;});}
    if(!Option&&!Card&&Shown0.Kind==EHit::Option){Option=OptionOf(Shown0);}
    if(!Option&&!Card&&Shown0.Kind==EHit::Hand&&Ring.Hand.IsValidIndex(Shown0.Index)){Card=&Ring.Hand[Shown0.Index];}
    if(Option){Out.Card=Option->Id;Out.IconId=Option->IconId;Out.Name=Option->Name;Out.Form=Option->Form;Out.Host=Option->TargetHost;}
    else if(Card){Out.Card=Card->Definition;Out.IconId=Card->IconId;Out.Name=Card->Name;Out.Form=Card->Form;Out.Host=Card->TargetHost;}
    else{return Out;}
    // Mid-drag the row under the pointer, when it takes the card.
    if(bDragging)
    {
        int32 Over=PinnedOver;
        if(Over==INDEX_NONE&&FSlateApplication::IsInitialized()&&GetCachedWidget().IsValid())
        {
            const FHit Under=HitAt(GetCachedGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
            if(Under.Kind==EHit::Row||Under.Kind==EHit::Installed){Over=Under.Host;}
        }
        FName Definition;
        if(Over!=INDEX_NONE&&(HeldTargets(Definition)&(1u<<Over))!=0){Out.Host=Over;}
    }
    Out.Slot=PreviewOn(Out.Card,Out.Host);
    return Out;
}
bool ULDWorkshop::HandleKey(const FKey& Key,bool bAlt)
{
    const int32 Index=Key==EKeys::One||Key==EKeys::NumPadOne?0:Key==EKeys::Two||Key==EKeys::NumPadTwo?1:Key==EKeys::Three||Key==EKeys::NumPadThree?2:INDEX_NONE;
    if(Index==INDEX_NONE||!Ring.bValid||!IsOpen()){return false;}
    // The first open batch takes the key.
    for(int32 ShownIndex=0;ShownIndex<Shown.Num();++ShownIndex)
    {
        if(!IsExpanded(ShownIndex)){continue;}
        const FBatch* Batch=BatchOf(ShownIndex);
        if(!Batch||!Batch->Options.IsValidIndex(Index)){return false;}
        Click(FHit{EHit::Option,ShownIndex,Index},bAlt);
        return true;
    }
    return false;
}
FReply ULDWorkshop::NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FHit Hit=HitAt(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
    const bool bRight=Event.GetEffectingButton()==EKeys::RightMouseButton;
    if(Hit.IsNone())
    {
        // A click on the world puts a selected card back; the click itself still reaches the world.
        if(!Selected.IsNone()){Selected=NAME_None;}
        return FReply::Unhandled();
    }
    if(Event.GetEffectingButton()!=EKeys::LeftMouseButton&&!bRight){return FReply::Unhandled();}
    // A card or an option may be dragged: the press waits for a move or a release.
    const bool bDraggable=!bRight&&(Hit.Kind==EHit::Hand||Hit.Kind==EHit::Installed||Hit.Kind==EHit::Option);
    if(bDraggable&&GetCachedWidget().IsValid())
    {
        bPressing=true;bDragging=false;PressHit=Hit;PressAt=Event.GetScreenSpacePosition();
        return FReply::Handled().CaptureMouse(GetCachedWidget().ToSharedRef());
    }
    Click(Hit,bRight);
    return FReply::Handled();
}
FReply ULDWorkshop::NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event)
{
    if(bPressing&&!bDragging&&FVector2D::Distance(Event.GetScreenSpacePosition(),PressAt)>=8.f){BeginDrag();}
    return bPressing?FReply::Handled():Super::NativeOnMouseMove(Geometry,Event);
}
FReply ULDWorkshop::NativeOnMouseButtonUp(const FGeometry& Geometry,const FPointerEvent& Event)
{
    if(!bPressing||Event.GetEffectingButton()!=EKeys::LeftMouseButton){return Super::NativeOnMouseButtonUp(Geometry,Event);}
    bPressing=false;
    if(bDragging){DropAt(HitAt(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())));}
    else{Click(PressHit,false);}
    bDragging=false;
    return FReply::Handled().ReleaseMouseCapture();
}
void ULDWorkshop::BeginDrag()
{
    bDragging=true;bDragFromRow=false;
    Selected=NAME_None;DraggedOption=FHit();
    switch(PressHit.Kind)
    {
    case EHit::Hand: if(Ring.Hand.IsValidIndex(PressHit.Index)){Selected=Ring.Hand[PressHit.Index].Key;}break;
    case EHit::Installed:
        if(Ring.Hosts.IsValidIndex(PressHit.Host)&&Ring.Hosts[PressHit.Host].Cards.IsValidIndex(PressHit.Index))
        {Selected=Ring.Hosts[PressHit.Host].Cards[PressHit.Index].Keys.Last();bDragFromRow=true;}
        break;
    case EHit::Option: if(OptionOf(PressHit)){DraggedOption=PressHit;}break;
    default: break;
    }
    if(Selected.IsNone()&&DraggedOption.IsNone()){bDragging=false;bPressing=false;return;}
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
}
void ULDWorkshop::DropAt(const FHit& Target)
{
    bDragging=false;
    const bool bOnRow=Target.Kind==EHit::Row||Target.Kind==EHit::Installed;
    // An option dropped on a row: picked and installed there (a Q/W/E row through PickCardOn, the body row as a plain pick);
    // anywhere else it stays on offer.
    if(!DraggedOption.IsNone())
    {
        const FHit Dragged=DraggedOption;DraggedOption=FHit();
        const FBatch* Batch=BatchOf(Dragged.Host);
        if(!bOnRow||!Batch||!Choices.IsValid()){return;}
        if(Target.Host>=1&&Target.Host<=3){Choices->PickCardOn(Batch->Offer,Dragged.Index,uint8(Target.Host-1));}
        else if(const FOption* Option=OptionOf(Dragged);Option&&Option->TargetHost==Target.Host){Choices->PickCard(Batch->Offer,Dragged.Index,true);}
        else if(Option){Tell(FString::Printf(TEXT("这张牌只能%s"),*FormPlace(Option->Form)));}
        return;
    }
    if(bOnRow&&!(Target.Kind==EHit::Installed&&Ring.Hosts.IsValidIndex(Target.Host)&&Ring.Hosts[Target.Host].Cards.IsValidIndex(Target.Index)
        &&Ring.Hosts[Target.Host].Cards[Target.Index].Keys.Contains(Selected)))
    {
        // A card goes through the row's own click path.
        Click(FHit{EHit::Row,Target.Host,INDEX_NONE},false);
    }
    else if(!bOnRow&&bDragFromRow&&Storage.IsValid()){Storage->DropInStorage(Selected);}
    Selected=NAME_None;bDragFromRow=false;
}
FReply ULDWorkshop::NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FHit Hit=HitAt(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
    if(Hit.Kind==EHit::Stat&&StatBar.IsValid()&&Event.GetWheelDelta()!=0.f)
    {
        if(Event.GetWheelDelta()>0.f)
        {
            if(StatBar->Allocate(Hit.Index,1)&&!IsOpen()){LDWidgets::PlayCue(this,ELDAudioCue::UIClick);}
        }
        else if(IsOpen())
        {
            StatBar->Refund(Hit.Index);
        }
        return FReply::Handled();
    }
    return Super::NativeOnMouseWheel(Geometry,Event);
}
void ULDWorkshop::ProbeClick(EHit Kind,int32 Host,int32 Index,bool bRight)
{
#if WITH_DEV_AUTOMATION_TESTS
    Click(FHit{Kind,Host,Index},bRight);
#endif
}
void ULDWorkshop::Click(const FHit& Hit,bool bRight)
{
    ULDComponentStorage* Cards=Storage.Get();
    ULDChoicesPanel* Tray=Choices.Get();
    const FCard* Held=SelectedCard();
    if(Hit.Kind!=EHit::Delivery&&Hit.Kind!=EHit::Row){PickerHost=INDEX_NONE;}
    switch(Hit.Kind)
    {
    case EHit::Batch:
        if(const FBatch* Batch=BatchOf(Hit.Host))
        {
            const bool bOpen=!IsExpanded(Hit.Host);
            Folded.Add(Batch->Offer,bOpen);
            if(bOpen){OpenSection=ESection::Batches;}
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        }
        return;
    case EHit::Reroll: if(const FBatch* Batch=BatchOf(Hit.Host);Batch&&Tray){Tray->RerollCards(Batch->Offer);}return;
    case EHit::Stash:
        // Stash: the batch folds and goes to the end of the list; its cards wait.
        if(const FBatch* Batch=BatchOf(Hit.Host))
        {
            const FGuid Id=Batch->Offer;
            Stashed.Remove(Id);Stashed.Add(Id);Folded.Add(Id,false);
            ModelKey.bBuilt=false;Rebuild();
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        }
        return;
    case EHit::Option:
    {
        // A click picks the option and installs it on its suggested place; a right click (Alt+1/2/3) only collects it.
        const FBatch* Batch=BatchOf(Hit.Host);
        if(!Batch||!Tray||!Batch->Options.IsValidIndex(Hit.Index)){return;}
        Tray->PickCard(Batch->Offer,Hit.Index,!bRight);
        return;
    }
    // A section header shows its section (and keeps it open when the wing is short), or folds it when shown.
    case EHit::Library:
        bLibraryOpen=!bLibraryShown;
        OpenSection=bLibraryOpen?ESection::Library:ESection::Batches;
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    case EHit::ShopHead:
        bShopOpen=!bShopShown;
        OpenSection=bShopOpen?ESection::Shop:ESection::Batches;
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    case EHit::Hand:
        if(!Ring.Hand.IsValidIndex(Hit.Index)){return;}
        if(bRight){Selected=NAME_None;return;}
        // A click installs it on its suggested place; with none, it stays selected for a row.
        if(const FCard& Card=Ring.Hand[Hit.Index];Card.TargetHost!=INDEX_NONE&&Cards)
        {
            Selected=Card.Key;
            Click(FHit{EHit::Row,Card.TargetHost,INDEX_NONE},false);
            Selected=NAME_None;
            return;
        }
        Selected=Selected==Ring.Hand[Hit.Index].Key?NAME_None:Ring.Hand[Hit.Index].Key;
        if(Cards){Cards->MarkSeen(Ring.Hand[Hit.Index].Key);}
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    case EHit::Row:
    {
        if(bRight||!Ring.Hosts.IsValidIndex(Hit.Host)){return;}
        const FHost& Host=Ring.Hosts[Hit.Host];
        if(!Held)
        {
            // Empty-handed: a Q/W/E row's delivery strip opens or folds; a locked one names its rest.
            if(Host.bLocked){Tell(FString::Printf(TEXT("R%d 休息时解锁这个技能槽"),Host.UnlockRest));return;}
            if(const LDHUD::FDeliveryPicker* Picker=PickerOf(Hit.Host);Picker&&Picker->bShown&&!Picker->bLocked)
            {
                PickerHost=PickerHost==Hit.Host?INDEX_NONE:Hit.Host;
                LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
            }
            return;
        }
        if(!Cards){return;}
        if(HostFormOf(Held->Form)!=Host.Form||(Host.Form==ELDCardForm::Skill&&Host.Active.IsNone()))
        {
            Tell(Host.bLocked?FString::Printf(TEXT("R%d 休息时解锁这个技能槽"),Host.UnlockRest):FString::Printf(TEXT("这张牌只能%s"),*FormPlace(Held->Form)));
            return;
        }
        // A new build card on a Q/W/E skill: the preview's refusal (delivery, momentum, capacity) is told here.
        if(Held->Form==ELDCardForm::Build&&Ring.Hand.ContainsByPredicate([this](const FCard& Card){return Card.Key==Selected;}))
        {
            const LDHUD::FCraftSlotPreview* Row=PreviewOn(Held->Definition,Hit.Host);
            if(Row&&Row->Fit!=LDHUD::ECraftFit::Fits&&Row->Fit!=LDHUD::ECraftFit::Empty){Tell(Row->Reason);return;}
        }
        Cards->DropOn(Selected,Host.Column,NAME_None);
        PickerHost=INDEX_NONE;
        return;
    }
    case EHit::Delivery:
    {
        // One click picks the delivery; the held one does nothing.
        const LDHUD::FDeliveryPicker* Picker=PickerOf(Hit.Host);
        if(!Tray||bRight||!Picker||!Picker->Options.IsValidIndex(Hit.Index)){return;}
        const LDHUD::FDeliveryOption& Option=Picker->Options[Hit.Index];
        if(!Option.bCurrent){Tray->SetDelivery(Picker->Slot,Option.Row);PickerHost=INDEX_NONE;}
        return;
    }
    case EHit::Installed:
    {
        if(!Ring.Hosts.IsValidIndex(Hit.Host)||!Ring.Hosts[Hit.Host].Cards.IsValidIndex(Hit.Index)||!Cards){return;}
        if(Held&&!bRight){Click(FHit{EHit::Row,Hit.Host,INDEX_NONE},false);return;}
        // Without a card in hand a click takes one copy back to the library.
        Cards->DropInStorage(Ring.Hosts[Hit.Host].Cards[Hit.Index].Keys.Last());
        return;
    }
    case EHit::Stat:
        if(!StatBar.IsValid()){return;}
        // The field's marking menu: left click uses modifier step (+1 / Shift +5 / Ctrl -> 18), right click adds a burst;
        // the board's stat cells refund on right click.
        if(!IsOpen())
        {
            if(StatBar->Allocate(Hit.Index,bRight?RingBurst:0)){LDWidgets::PlayCue(this,ELDAudioCue::UIClick);}
        }
        else if(bRight){StatBar->Refund(Hit.Index);}else{StatBar->Allocate(Hit.Index);}
        return;
    case EHit::Mark:
    {
        // Each click marks one more copy of the row; past the last copy the row clears.
        if(!Ring.Hand.IsValidIndex(Hit.Index)){return;}
        const FCard& Card=Ring.Hand[Hit.Index];
        if(const FName* Next=Card.Keys.FindByPredicate([this](FName Key){return !Marked.Contains(Key);})){Marked.Add(*Next);}
        else{Marked.RemoveAll([&Card](FName Key){return Card.Keys.Contains(Key);});}
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    }
    case EHit::Sell:
        if(Marked.IsEmpty()){Tell(TEXT("先勾选要卖的牌"));return;}
        if(Cards){Cards->SellCards(Marked);}
        return;
    case EHit::Trade:
        if(Marked.Num()!=LDProgression::CardTradeCount){Tell(FString::Printf(TEXT("三换一要正好勾选 %d 张牌"),LDProgression::CardTradeCount));return;}
        if(Cards){Cards->TradeCards(Marked);}
        return;
    case EHit::Respec: if(Tray){Tray->Respec();}return;
    case EHit::Shop:
        if(!Tray||!Ring.Shop.IsValidIndex(Hit.Index)){return;}
        if(!Ring.bShopOpen){Tell(LDHUD::GrowthReasonText(ELDGrowthReason::NotRestWindow));return;}
        if(Ring.Shop[Hit.Index].Slot==FLDBuildCommand::ShopSkillPointSlot){Tray->BuyShopSkillPoint();}
        else{Tray->BuyShopSlot(Ring.Shop[Hit.Index].Slot);}
        return;
    case EHit::ShopRefresh:
        if(!Ring.bShopOpen){Tell(LDHUD::GrowthReasonText(ELDGrowthReason::NotRestWindow));return;}
        if(Tray){Tray->RefreshShopShelf();}
        return;
    default: return;
    }
}

// ---- hover ---------------------------------------------------------------------------------------------------------------

ULDWorkshop::FRingCallout ULDWorkshop::BuildRingCallout(int32 Stat) const
{
    FRingCallout Out;
    if(!Ring.Stats.IsValidIndex(Stat)||!Latest.Content){return Out;}
    const TArray<const FLDDemoStatDefinition*> StatDefs=Latest.Content->StatsInDesignOrder();
    if(!StatDefs.IsValidIndex(Stat)){return Out;}
    const int32 Pts=Ring.Stats[Stat].Points;
    const int32 Step=RingAllocateStep(Stat);
    Out.StatName=Ring.Stats[Stat].Name;
    Out.FromPoints=FString::FromInt(Pts);
    const LDHUD::FStatHoverPreview Preview=LDHUD::StatHoverPreview(*StatDefs[Stat],Pts,Step,1,false,Latest.Attributes,
        *Latest.Content,nullptr,View0.bValid?&View0:nullptr,Latest.Combat);
    if(Ring.Unspent>0)
    {
        Out.ToPoints=FString::Printf(TEXT(" → %d"),Pts+Step);
        const TArray<LDHUD::FStatEffectView> PerPoint=LDHUD::StatEffects(*StatDefs[Stat],Latest.Attributes);
        FString Left,Right;
        if(Preview.DeltaSummary.Split(TEXT("（"),&Left,&Right))
        {
            Right.RemoveFromEnd(TEXT("）"));
            TArray<FString> Items;
            Right.ParseIntoArray(Items,TEXT(", "),true);
            for(int32 Idx=0;Idx<Items.Num();++Idx)
            {
                const FString& Item=Items[Idx];
                int32 Space=INDEX_NONE;
                if(Item.FindLastChar(TEXT(' '),Space)&&Space>0)
                {
                    FString Amt=Item.Left(Space).TrimStartAndEnd();
                    const FString Lbl=Item.Mid(Space+1).TrimStartAndEnd();
                    // Prefer clean percentage steps (e.g. +2%) over "次/分钟" when StatEffects carries a % per-point term.
                    if(Amt.Contains(TEXT("次/分钟"))&&PerPoint.IsValidIndex(Idx)&&PerPoint[Idx].PerPoint.EndsWith(TEXT("%")))
                    {
                        FString Num=PerPoint[Idx].PerPoint;Num.RemoveFromStart(TEXT("+"));Num.RemoveFromEnd(TEXT("%"));
                        if(Num.IsNumeric())
                        {
                            Amt=FString::Printf(TEXT("+%s%%"),*FString::SanitizeFloat(FCString::Atod(*Num)*double(Step),0));
                            Amt.ReplaceInline(TEXT(".0%"),TEXT("%"));
                        }
                    }
                    Out.Gains.Add({Amt,Lbl});
                }
                else{Out.Gains.Add({Item,FString()});}
            }
        }
    }
    else
    {
        for(const FDerived& Row:Ring.Derived)
        {
            if(Row.Source==Stat){Out.Gains.Add({Row.Value,Row.Name});}
        }
    }
    const int32 Threshold=FMath::Max(1,Ring.Keystone);
    const TCHAR* KsName=LDTerms::KeystoneName(Ring.Stats[Stat].Id);
    Out.bKeystoneActive=Pts>=Threshold;
    Out.KeystoneHead=Out.bKeystoneActive
        ?FString::Printf(TEXT("★ %s · 已激活"),KsName)
        :FString::Printf(TEXT("◇ %s · %d/%d"),KsName,Pts,Threshold);
    FString Prefix,RuleBody;
    if(Preview.KeystoneRule.Split(TEXT("】："),&Prefix,&RuleBody)){Out.KeystoneRule=RuleBody.TrimStartAndEnd();}
    else{Out.KeystoneRule=Preview.KeystoneRule;}
    return Out;
}

ULDWorkshop::FInfo ULDWorkshop::InfoOf(const FHit& Hit) const
{
    FInfo Out;
    const FLDDemoContentDefinitions* Content=Latest.Content;
    // A card: its sentence's parts as gain lines, the costs it adds on its suggested row, the row and the changed numbers.
    const auto CardInfo=[&](FName Definition,int32 TargetHost,const FString& Target)
    {
        const LDHUD::FCardFaceView Card=LDHUD::CardFace(Definition,Content,Latest.Stats);
        if(!Card.bKnown){return;}
        Out.Name=Card.Name;
        Out.Kind=Card.Form==ELDCardForm::Build?FString(TEXT("构筑牌")):FString(LDTerms::CardTypeName(uint8(Card.Type)));
        TArray<FString> Parts;
        Card.SentencePlain.ParseIntoArray(Parts,TEXT("；"),true);
        for(FString& Part:Parts){Part.TrimStartAndEndInline();Part.RemoveFromEnd(TEXT("。"));if(!Part.IsEmpty()){Out.Gains.Add(Part);}}
        // A build card's clauses: what it provides its skill and what it needs there.
        Out.Body=LDHUD::CardTermsLine(Content,Definition);
        const LDHUD::FCraftSlotPreview* Row=PreviewOn(Definition,TargetHost);
        if(Row&&Row->Fit==LDHUD::ECraftFit::Fits)
        {
            // The costs read in red (more 劲, a longer cooldown or windup); the target row; its 劲 and the first other change.
            for(const FString& Change:Row->Changes){if(IsCost(Change)){Out.Costs.Add(StepOf(Change));}}
            Out.Target=Target;
            Out.Delta=FString::Printf(TEXT("劲 %s"),*Points(Ring.Hosts[TargetHost].CostP2));
            for(const FString& Change:Row->Changes)
            {
                if(Change.StartsWith(TEXT("劲耗"))){Out.Delta=Change.Replace(TEXT("劲耗"),TEXT("劲")).Replace(TEXT(" → "),TEXT("→"));}
                else if(Out.Extra.IsEmpty()&&!IsCost(Change)&&!Change.StartsWith(TEXT("前摇"))){Out.Extra=StepOf(Change);}
            }
        }
        else if(Row){Out.Costs.Add(Row->Reason);}
        else if(!Target.IsEmpty()){Out.Target=Target;}
        // A cost clause of the sentence (windup, cooldown, 劲) is written once, in red, when the preview states the costs.
        if(Row&&Row->Fit==LDHUD::ECraftFit::Fits&&!Out.Costs.IsEmpty())
        {
            Out.Gains.RemoveAll([](const FString& Gain)
            {
                return Gain.StartsWith(TEXT("前摇"))||Gain.StartsWith(TEXT("冷却"))||Gain.StartsWith(TEXT("消耗"))||Gain.StartsWith(TEXT("劲耗"));
            });
        }
    };
    switch(Hit.Kind)
    {
    case EHit::Option:
        if(const FOption* Option=OptionOf(Hit)){CardInfo(Option->Id,Option->TargetHost,Option->Target);}
        break;
    case EHit::Hand:
        if(Ring.Hand.IsValidIndex(Hit.Index)){CardInfo(Ring.Hand[Hit.Index].Definition,Ring.Hand[Hit.Index].TargetHost,Ring.Hand[Hit.Index].Target);}
        break;
    case EHit::Installed:
        if(Ring.Hosts.IsValidIndex(Hit.Host)&&Ring.Hosts[Hit.Host].Cards.IsValidIndex(Hit.Index))
        {
            const FCard& Card=Ring.Hosts[Hit.Host].Cards[Hit.Index];
            const LDHUD::FCardFaceView Face0=LDHUD::CardFace(Card.Definition,Content,Latest.Stats);
            Out.Name=Face0.Name;
            Out.Kind=Face0.Form==ELDCardForm::Build?FString(TEXT("构筑牌")):FString(LDTerms::CardTypeName(uint8(Face0.Type)));
            Out.Body=Face0.SentencePlain;
            int32 Badge=INDEX_NONE;FString Line;
            if(LiveOf(Card,Badge,Line)){Out.Extra=Line;}
        }
        break;
    case EHit::Row:
        if(Ring.Hosts.IsValidIndex(Hit.Host))
        {
            const FHost& Host=Ring.Hosts[Hit.Host];
            if(const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Host.Active))
            {
                const LDHUD::FCraftDescription Craft=LDHUD::CraftDescription(*Content,*Crafted,Latest.Stats,LDHUD::InstalledBuildCards(View0,Host.Active,Content));
                Out.Name=Craft.Name;Out.Kind=Host.Key;Out.Body=FString::Join(Craft.Lines,TEXT("\n"));
                if(!Host.bCastable){Out.Costs.Add(FString::Printf(TEXT("劲耗超过劲条 %s，放不出来"),*Points(Content->Parameters.Momentum.MaxP2)));}
            }
            else if(Host.bLocked){Out.Name=Host.Key;Out.Body=FString::Printf(TEXT("R%d 休息时解锁。"),Host.UnlockRest);}
        }
        break;
    case EHit::Stat:
        if(IsOpen()&&Ring.Stats.IsValidIndex(Hit.Index)&&Content)
        {
            const FRingCallout Callout=BuildRingCallout(Hit.Index);
            Out.Name=Callout.StatName;
            Out.Kind=Callout.KeystoneHead;
            for(const FRingGainRow& Row:Callout.Gains)
            {
                Out.Gains.Add(Row.Label.IsEmpty()?Row.Amount:(Row.Amount+TEXT(" ")+Row.Label));
            }
            if(!Callout.KeystoneRule.IsEmpty()){Out.Body=Callout.KeystoneRule;}
        }
        break;
    case EHit::Shop:
        if(Ring.Shop.IsValidIndex(Hit.Index))
        {
            const FShopItem& Item=Ring.Shop[Hit.Index];
            if(Item.Kind==ELDShopItemKind::Card){CardInfo(Item.Id,INDEX_NONE,FString());}
            else{Out.Name=Item.Name;Out.Body=TEXT("一组构筑牌三选一；没有能装的白板技能时改为普通牌。");}
            if(!Ring.bShopOpen){Out.Costs.Add(TEXT("休息开放"));}
        }
        break;
    default: break;
    }
    return Out;
}

bool ULDWorkshop::LiveOf(const FCard& Card,int32& Badge,FString& Line) const
{
    Badge=INDEX_NONE;Line.Reset();
    const FLDCombatOwnerView* Own=Latest.Combat;
    if(!Own){return false;}
    const FName Definition=Card.Definition;
    // The stack counts the authority publishes for the own installed cards (FLDCombatOwnerView::CardStacks, by serial; no
    // row is 0): the highest among this tile's copies, and the card's step from its first effect.
    int32 Stacked=0;
    if(Latest.Progression)
    {
        for(const FName& Key:Card.Keys)
        {
            const FLDCardInstanceView* Owned=LDHUD::FindCard(*Latest.Progression,Key);
            if(!Owned){continue;}
            for(const FLDCombatCardStackView& Row:Own->CardStacks){if(Row.Serial==Owned->Serial){Stacked=FMath::Max(Stacked,Row.Count);}}
        }
    }
    const FLDDemoCardDefinition* Rules=LDHUD::CardDefinitionOf(Latest.Content,Definition);
    const FLDDemoEffectDefinition* Step=Rules&&!Rules->Effects.IsEmpty()?&Rules->Effects[0]:nullptr;
    const int32 StepPercent=Step?int32(Step->RatioBp/100):0;
    // The grow cards' match growth, summed by stat (Y19 max HP, Y20 AD/AP, Y21 armor/MR, A13 attack speed, D09 move speed).
    const auto Grown=[Own](ELDDemoBonusStat Stat){int64 Sum=0;for(const FLDDemoStatBonus& Row:Own->CardGrowth){if(Row.Stat==Stat){Sum+=Row.Amount;}}return Sum;};
    const FString Id=Definition.ToString();
    if(Id==TEXT("card_heated_up"))
    {
        Badge=Own->PreviewFocusHits;
        Line=FString::Printf(TEXT("现在 %d 层 · 攻速 +%d%%"),Own->PreviewFocusHits,Own->PreviewFocusHits*4);
    }
    else if(Id==TEXT("card_grow_fat"))
    {
        const int64 HP=Grown(ELDDemoBonusStat::MaxHPFlat)/100;
        Badge=int32(HP/18);Line=FString::Printf(TEXT("本局已 +%lld 生命上限"),HP);
    }
    else if(Id==TEXT("card_kill_streak"))
    {
        const int64 AP=Grown(ELDDemoBonusStat::APFlat)/100;
        Badge=int32(AP/6);Line=FString::Printf(TEXT("本局已 +%lld 攻击力、+%lld 法强"),AP*4/6,AP);
    }
    else if(Id==TEXT("card_tough_skin"))
    {
        const int64 Armor=Grown(ELDDemoBonusStat::ArmorFlat)/100,Resist=Grown(ELDDemoBonusStat::MagicResistFlat)/100;
        Badge=int32(Armor/3);Line=FString::Printf(TEXT("本局已 +%lld 护甲、+%lld 魔抗"),Armor,Resist);
    }
    else if(Id==TEXT("card_muscle_memory"))
    {
        const int64 Bp=Grown(ELDDemoBonusStat::AttackSpeedBonusRatio);
        Badge=int32(Bp/100);Line=FString::Printf(TEXT("本局已 +%d 攻击力、攻速 +%d%%"),int32(Bp/100)*2,int32(Bp/100));
    }
    else if(Id==TEXT("card_thick_hide"))
    {
        const int64 Armor=Latest.Stats.ArmorP2/100;
        Line=FString::Printf(TEXT("现在 %lld 护甲 → 生命上限 +%lld"),Armor,Armor*6);
    }
    else if(Id==TEXT("card_quick_hands")||Id==TEXT("card_slow_craft")||Id==TEXT("card_quick_brain")||Id==TEXT("card_run_hit"))
    {
        // The projected attribute's final value (and base), as the authority projects it for this owner.
        const auto Value=[this](ELDProjectedAttribute Attribute,bool bBase)
        {
            const FLDCombatAttributeRowView* Row=Latest.Attributes.FindByPredicate([Attribute](const FLDCombatAttributeRowView& Each){return Each.Attribute==uint8(Attribute);});
            const FLDDemoRational* Number=Row?(bBase?&Row->Base:&Row->Final):nullptr;
            return Number&&Number->Denominator>0?double(Number->Numerator)/double(Number->Denominator):0.;
        };
        if(Latest.Attributes.IsEmpty()){return false;}
        if(Id==TEXT("card_quick_hands"))
        {
            const double Speed=Value(ELDProjectedAttribute::AttackSpeed,false);
            Line=FString::Printf(TEXT("现在攻速 %.2f 次/秒 → 多打一下的概率 +%d%%"),Speed,int32(FMath::Max(0.,Speed-1.35)/.1*18.));
        }
        else if(Id==TEXT("card_slow_craft"))
        {
            const double Speed=Value(ELDProjectedAttribute::AttackSpeed,false);
            Line=FString::Printf(TEXT("现在攻速 %.2f 次/秒 → 普攻伤害 +%d%%"),Speed,int32(FMath::Max(0.,1.2-Speed)/.1*8.));
        }
        else if(Id==TEXT("card_quick_brain"))
        {
            const int32 Haste=int32(Value(ELDProjectedAttribute::CooldownHaste,false));
            Line=FString::Printf(TEXT("现在技能急速 %d → 每次技能命中多回 %d 劲"),Haste,Haste/10);
        }
        else
        {
            const double Base=Value(ELDProjectedAttribute::MoveSpeed,true),Now=Value(ELDProjectedAttribute::MoveSpeed,false);
            const int32 Above=Base>0.?int32(FMath::Max(0.,Now/Base-1.)*100.):0;
            Line=FString::Printf(TEXT("现在移速比基础高 %d%% → 伤害 +%d%%"),Above,Above/10*5);
        }
    }
    else if(Id==TEXT("card_held_shot")){Badge=Stacked;Line=FString::Printf(TEXT("已闲置 %d 秒 · 下一次伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else if(Id==TEXT("card_charge_up")){Badge=Stacked;Line=FString::Printf(TEXT("已 %d 秒没出伤害 · 下一次伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else if(Id==TEXT("card_practice")){Badge=Stacked;Line=FString::Printf(TEXT("本局命中选手 %d 次 · 伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else if(Id==TEXT("card_combo_chain")){Badge=Stacked;Line=FString::Printf(TEXT("最近放过 %d 个其他技能 · 这次伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else if(Id==TEXT("card_turf_growth")){Badge=Stacked;Line=FString::Printf(TEXT("在自己的地面上站了 %d 秒 · 伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else if(Id==TEXT("card_tally"))
    {
        Badge=Stacked;
        Line=Step&&Step->Count>0?FString::Printf(TEXT("记了 %d / %d 笔"),Stacked,Step->Count):FString::Printf(TEXT("记了 %d 笔"),Stacked);
    }
    else if(Id==TEXT("card_breach_fist"))
    {
        // The breach this card stacks on targets: the most layers on a contender in view now (the own observed frame).
        int32 Most=0;
        const ALDPlayerController* PC=GetOwningPlayer<ALDPlayerController>();
        const ALDWorldViewRelay* Relay=PC?PC->LocalView():nullptr;
        const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
        if(Read.Frame)
        {
            for(const FLDObservedUnitView& Unit:Read.Frame->Units)
            {
                if(Unit.Kind!=ELDObservedUnitKind::Contender||Unit.ContenderId==PC->OwnerState.ContenderId){continue;}
                for(const FLDObservedStatus& Status:Unit.Statuses){if(Status.StatusId==uint8(ELDDemoStatusId::Exposed)){Most=FMath::Max<int32>(Most,Status.Stacks);}}
            }
        }
        Line=Most>0?FString::Printf(TEXT("看得见的对手身上最多 %d 层破防"),Most):FString(TEXT("看得见的对手身上没有破防"));
    }
    else if(Id==TEXT("card_berserk"))
    {
        const int32 Missing=Own->MaxHPP2>0?int32(FMath::Clamp(100-Own->HPP2*100/Own->MaxHPP2,int64(0),int64(100))):0;
        Line=FString::Printf(TEXT("现在少 %d%% 生命 → 攻速 +%d%%"),Missing,Missing);
    }
    else{return false;}
    return true;
}

// ---- paint ---------------------------------------------------------------------------------------------------------------

namespace
{
// A right-wing section's header line: the fold mark, the section's icon and its figure over a fading hairline; returns where
// the figure ends.
float PaintSectionHead(FPainter& P,const FBox2D& Head,float U,float F,bool bOpen,bool bHot,EIcon Icon,const FString& Figure)
{
    const float Y=float(Head.GetCenter().Y);
    float X=float(Head.Min.X)+2.f*U;
    PaintFold(P,FVector2D(X+5.f*U,Y),9.f*U,bOpen,bHot?Glass::Ice:Glass::Mist);X+=18.f*U;
    PaintIcon(P,Icon,FVector2D(X,Y-10.f*F),20.f*F,bHot?Glass::Ice:Glass::Ice.CopyWithNewOpacity(.85f));
    X+=20.f*F*IconWidth(Icon)+8.f*F;
    if(!Figure.IsEmpty()){X+=float(P.Text(Figure,FVector2D(X,Y),Face(EFace::Figure,22.f,F),Glass::Ice,FVector2D(0.,.5)).X);}
    const float Line=float(Head.Max.Y)-1.f*U;
    P.Stroke({FVector2D(Head.Min.X,Line),FVector2D(Head.Max.X,Line)},1.f*U,Glass::Ice.CopyWithNewOpacity(.16f),false,Glass::Ice.CopyWithNewOpacity(0.f));
    return X;
}
}

void ULDWorkshop::PaintTile(FPainter& P,const FBox2D& Box,const FString& IconId,const FString& Name,ELDCardForm Form,FName Definition,
    ETile State,const FString& Tag,bool bBigTag) const
{
    const float U=Layout.U,F=Layout.F;
    const float Saved=P.Opacity;
    if(State==ETile::Dim){P.Opacity*=.3f;}
    const bool bBody=Form==ELDCardForm::Body;
    const float CutBy=bBody?FMath::Min(14.f*U,float(Box.GetSize().X)*.27f):0.f;
    const TArray<FVector2D> Shape=bBody?Cut(Box,CutBy):RectOf(Box);
    if(State==ETile::Hot||State==ETile::Ghost){P.Fill(bBody?Cut(Grow(Box,3.f*U),CutBy):RectOf(Grow(Box,3.f*U)),LDBroadcast::Ink);}
    P.Fill(Shape,LDBroadcast::Panel);
    UTexture2D* Icon=IconId.IsEmpty()||LDUIIcons::IsPendingArt(IconId)?nullptr:LDUIIcons::Find(IconId);
    if(Icon){P.Image(Icon,Box,FLinearColor::White,bBody?&Shape:nullptr);}
    else if(!Name.IsEmpty()){P.Text(Name.Left(1),Box.GetCenter(),Face(EFace::Heavy,float(Box.GetSize().Y)*.5f/FMath::Max(U,.01f),U),LDBroadcast::White,FVector2D(.5,.5));}
    // The element strip along the bottom.
    const ELDDemoElement Element=CardElement(Latest.Content,Definition);
    if(Element!=ELDDemoElement::None){P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Max.Y-Box.GetSize().Y*.18f),Box.Max)),ElementInk(Element));}
    const bool bStrong=State==ETile::Hot||State==ETile::Ghost;
    const FLinearColor Edge=bStrong?Glass::Ice:Glass::Ice.CopyWithNewOpacity(.32f);
    if(bBody){P.Stroke(Shape,(bStrong?2.5f:1.f)*U,Edge,true);}
    else{Frame(P,Box,(bStrong?2.5f:1.f)*U,Edge);}
    // The suggested place's tag on the top-right corner.
    if(!Tag.IsEmpty())
    {
        const bool bWord=Tag==TEXT("体");
        const FSlateFontInfo Font=bWord?Face(EFace::Heavy,bBigTag?18.f:16.f,F):Face(EFace::Figure,bBigTag?22.f:19.f,F);
        const float W=FMath::Max((bBigTag?26.f:20.f)*U,WidthOf(Tag,Font)+8.f*U);
        const float H=(bBigTag?24.f:22.f)*U;
        const FBox2D Chip(FVector2D(Box.Max.X+6.f*U-W,Box.Min.Y-8.f*U),FVector2D(Box.Max.X+6.f*U,Box.Min.Y-8.f*U+H));
        P.Fill(RectOf(Chip),LDBroadcast::White);
        P.Text(Tag,Chip.GetCenter(),Font,LDBroadcast::Ink,FVector2D(.5,.5));
    }
    P.Opacity=Saved;
}

void ULDWorkshop::PaintLeft(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const FRowPreview Preview=PreviewOf();
    const bool bAdds=Preview.Slot&&Preview.Slot->Fit==LDHUD::ECraftFit::Fits;
    FName HeldDefinition;
    const uint8 Targets=bDragging||!Selected.IsNone()?HeldTargets(HeldDefinition):0;
    const bool bHolding=bDragging||!Selected.IsNone();
    // 构筑 n/cap and the capacity ticks (white installed, orange the previewed one).
    {
        const float X0=float(L.Left.Min.X),Y=(HeadTop+20.f)*U;
        float X=X0;
        X+=float(P.Text(TEXT("构筑"),FVector2D(X,Y),Face(EFace::Heavy,28.f,F),LDBroadcast::White,FVector2D(0.,.5)).X)+14.f*U;
        const int32 Next=Ring.Installed+(bAdds?1:0);
        X+=float(P.Text(FString::FromInt(Next),FVector2D(X,Y),Face(EFace::Figure,34.f,F),bAdds?LDBroadcast::Orange:LDBroadcast::White,FVector2D(0.,.5)).X);
        X+=float(P.Text(FString::Printf(TEXT("/%d"),Ring.Capacity),FVector2D(X,Y+4.f*U),Face(EFace::Figure,22.f,F),LDBroadcast::Grey,FVector2D(0.,.5)).X)+14.f*U;
        for(int32 Tick=0;Tick<Ring.Capacity;++Tick)
        {
            const FBox2D Cell(FVector2D(X,Y-10.f*U),FVector2D(X+16.f*U,Y+10.f*U));
            const TArray<FVector2D> Shape=Lean(Cell,2.f*U,2.f*U);
            if(Tick<Ring.Installed){P.Fill(Shape,LDBroadcast::White);}
            else if(Tick<Next){P.Fill(Shape,LDBroadcast::Orange);}
            else{P.Stroke(Shape,2.f*U,LDBroadcast::Mute,true);}
            X+=20.f*U;
        }
    }
    for(int32 HostIndex=0;HostIndex<L.Rows.Num();++HostIndex)
    {
        if(!L.Rows[HostIndex].bIsValid||!Ring.Hosts.IsValidIndex(HostIndex)){continue;}
        const FBox2D Row=L.Rows[HostIndex];
        const FHost& Host=Ring.Hosts[HostIndex];
        const bool bSkill=HostIndex>=1&&HostIndex<=3;
        const bool bHot=Preview.Host==HostIndex&&bAdds;
        const bool bTakes=bHolding&&(Targets&(1u<<HostIndex))!=0;
        const bool bRefuses=bHolding&&!bTakes;
        const float Saved=P.Opacity;
        if(bRefuses){P.Opacity*=.35f;}
        Glass::Panel(P,Row,U,bHot?1.f:bTakes||(Shown0.Kind==EHit::Row&&Shown0.Host==HostIndex)?.45f:0.f);
        // The key block: a keycap inset in the row.
        const FBox2D KeyBox(Row.Min+FVector2D(6.f,6.f)*U,FVector2D(Row.Min.X+(KeyWidth-2.f)*U,Row.Max.Y-6.f*U));
        const bool bLocked=bSkill&&(Host.bLocked||Host.Active.IsNone());
        {
            TArray<FVector2D> Cap=RoundRect(KeyBox,6.f*U);Cap.Pop();
            P.Fill(Cap,bLocked?Glass::Lift.CopyWithNewOpacity(.7f):Glass::Ice);
        }
        P.Text(HostIndex==0?FString(TEXT("体")):Host.Key,KeyBox.GetCenter(),HostIndex==0?Face(EFace::Heavy,26.f,F):Face(EFace::Figure,44.f,F),
            bLocked?LDBroadcast::Grey:LDBroadcast::Ink,FVector2D(.5,.5));
        if(bLocked)
        {
            P.Text(FString::Printf(TEXT("R%d"),Host.UnlockRest),FVector2D(Row.Min.X+68.f*U,Row.GetCenter().Y),Face(EFace::Figure,26.f,F),LDBroadcast::Grey,FVector2D(0.,.5));
            P.Opacity=Saved;
            continue;
        }
        if(bSkill)
        {
            // The name and 新; the 劲 cost, the cooldown with its castability, and the previewed change.
            float X=Row.Min.X+68.f*U;
            X+=float(P.Text(OneLine(Host.Name,Face(EFace::Heavy,22.f,F),300.f*U),FVector2D(X,Row.Min.Y+10.f*U),Face(EFace::Heavy,22.f,F),LDBroadcast::White).X);
            if(Host.bFresh)
            {
                const FSlateFontInfo Font=Face(EFace::Heavy,16.f,F);
                const FBox2D Chip(FVector2D(X+8.f*U,Row.Min.Y+12.f*U),FVector2D(X+8.f*U+WidthOf(TEXT("新"),Font)+14.f*U,Row.Min.Y+36.f*U));
                P.Fill(RectOf(Chip),LDBroadcast::Orange);P.Text(TEXT("新"),Chip.GetCenter(),Font,LDBroadcast::Ink,FVector2D(.5,.5));
            }
            const float Right=Row.Min.X+586.f*U;
            const LDHUD::FCraftSlotPreview* Change=bHot?Preview.Slot:nullptr;
            FString After;
            if(Change){for(const FString& Each:Change->Changes){if(Each.StartsWith(TEXT("劲耗"))){After=Each;}}}
            const FSlateFontInfo Big=Face(EFace::Figure,34.f,F);
            if(!After.IsEmpty())
            {
                // "劲耗 35 → 43": the old number grey with its arrow, the new one orange.
                FString From,To;
                After.Replace(TEXT("劲耗"),TEXT("")).Split(TEXT("→"),&From,&To);
                From.TrimStartAndEndInline();To.TrimStartAndEndInline();
                const float ToW=WidthOf(To,Big);
                P.Text(To,FVector2D(Right,Row.Min.Y+30.f*U),Big,LDBroadcast::Orange,FVector2D(1.,.5));
                const float FromW=float(P.Text(From+TEXT("→"),FVector2D(Right-ToW,Row.Min.Y+30.f*U),Big,LDBroadcast::Grey,FVector2D(1.,.5)).X);
                P.Text(TEXT("劲"),FVector2D(Right-ToW-FromW-8.f*U,Row.Min.Y+32.f*U),Face(EFace::Bold,18.f,F),LDBroadcast::Grey,FVector2D(1.,.5));
            }
            else
            {
                const FString Cost=Points(Host.CostP2);
                const float CostW=float(P.Text(Cost,FVector2D(Right,Row.Min.Y+30.f*U),Big,LDBroadcast::Gold,FVector2D(1.,.5)).X);
                P.Text(TEXT("劲"),FVector2D(Right-CostW-8.f*U,Row.Min.Y+32.f*U),Face(EFace::Bold,18.f,F),LDBroadcast::Grey,FVector2D(1.,.5));
            }
            // The cooldown and its castability mark (a check, or a red cross past the momentum bar).
            {
                FString Cooldown=Seconds(Host.CooldownMs);
                FLinearColor Ink=LDBroadcast::White;
                if(Change)
                {
                    for(const FString& Each:Change->Changes)
                    {
                        FString From,To;
                        if(!Each.StartsWith(LDTerms::WorkshopCooldown)||!Each.Split(TEXT("→"),&From,&To)){continue;}
                        From=From.Replace(LDTerms::WorkshopCooldown,TEXT("")).TrimStartAndEnd();From.RemoveFromEnd(TEXT("s"));
                        Cooldown=From+TEXT("→")+To.TrimStartAndEnd();Ink=LDBroadcast::Orange;
                    }
                }
                const float Mark=20.f*U;
                PaintCheck(P,FVector2D(Right-Mark,Row.Min.Y+54.f*U),Mark,Host.bCastable,Host.bCastable?LDBroadcast::White:LDBroadcast::LiveRed);
                P.Text(Cooldown,FVector2D(Right-Mark-8.f*U,Row.Min.Y+64.f*U),Face(EFace::Figure,24.f,F),Ink,FVector2D(1.,.5));
            }
            if(Change)
            {
                FString Extra;
                for(const FString& Each:Change->Changes)
                {
                    if(Each.StartsWith(TEXT("劲耗"))||Each.StartsWith(LDTerms::WorkshopCooldown)){continue;}
                    Extra=StepOf(Each);break;
                }
                if(!Extra.IsEmpty()){P.Text(OneLine(Extra,Face(EFace::Bold,18.f,F),206.f*U),FVector2D(Right,Row.Min.Y+90.f*U),Face(EFace::Bold,18.f,F),LDBroadcast::Orange,FVector2D(1.,.5));}
            }
        }
        P.Opacity=Saved;
    }
    // The installed tiles, the previewed tile after them, and the open delivery strip.
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Installed||!Ring.Hosts.IsValidIndex(Each.Hit.Host)||!Ring.Hosts[Each.Hit.Host].Cards.IsValidIndex(Each.Hit.Index)){continue;}
        const FCard& Card=Ring.Hosts[Each.Hit.Host].Cards[Each.Hit.Index];
        const bool bRefuses=bHolding&&(Targets&(1u<<Each.Hit.Host))==0;
        const bool bHeld=Card.Keys.Contains(Selected);
        PaintTile(P,Each.Box,Card.IconId,Card.Name,Card.Form,Card.Definition,bRefuses?ETile::Dim:bHeld||Shown0==Each.Hit?ETile::Hot:ETile::Plain);
    }
    for(const FBox2D& Rule:L.Rules)
    {
        const float X=float(Rule.GetCenter().X);
        P.Fill(RectOf(FBox2D(FVector2D(X-1.5f*U,Rule.Min.Y+4.f*U),FVector2D(X+1.5f*U,Rule.Max.Y-4.f*U))),LDBroadcast::Grey);
    }
    if(bAdds&&L.Rows.IsValidIndex(Preview.Host)&&Ring.Hosts.IsValidIndex(Preview.Host))
    {
        int32 Place=RuleAfter(Ring.Hosts[Preview.Host])!=INDEX_NONE?1:0;for(const FCard& Card:Ring.Hosts[Preview.Host].Cards){Place+=Card.Copies;}
        const FBox2D Row=L.Rows[Preview.Host];
        const FBox2D Tile=BoxAt(FVector2D(Row.Min.X+(68.f+(Place%5)*CardPitch)*U,Row.Min.Y+(48.f+(Place/5)*CardPitch)*U),FVector2D(CardSize,CardSize)*U);
        const float Saved=P.Opacity;P.Opacity*=.92f;
        PaintTile(P,Tile,Preview.IconId,Preview.Name,Preview.Form,Preview.Card,ETile::Hot);
        P.Opacity=Saved;
    }
    if(const LDHUD::FDeliveryPicker* Picker=IsOpen()?PickerOf(PickerHost):nullptr)
    {
        int32 HotIndex=INDEX_NONE;
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Kind!=EHit::Delivery||Each.Hit.Host!=PickerHost||!Picker->Options.IsValidIndex(Each.Hit.Index)){continue;}
            const LDHUD::FDeliveryOption& Option=Picker->Options[Each.Hit.Index];
            const bool bHot=Shown0==Each.Hit;
            if(bHot){HotIndex=Each.Hit.Index;}
            const float Saved=P.Opacity;
            if(!Option.bCurrent&&!bHot){P.Opacity*=.55f;}
            P.Fill(RectOf(Each.Box),LDBroadcast::Panel);
            if(UTexture2D* Icon=LDUIIcons::Find(Option.IconId)){P.Image(Icon,Each.Box);}
            Frame(P,Each.Box,(Option.bCurrent||bHot?3.f:1.f)*U,Option.bCurrent||bHot?LDBroadcast::White:LDBroadcast::Mute);
            P.Opacity=Saved;
        }
        // The hovered delivery: what moves over and what goes back.
        if(Picker->Options.IsValidIndex(HotIndex)&&L.Rows.IsValidIndex(PickerHost))
        {
            const LDHUD::FDeliveryOption& Option=Picker->Options[HotIndex];
            const FBox2D Row=L.Rows[PickerHost];
            const float X=Row.Min.X+(68.f+Picker->Options.Num()*56.f+8.f)*U;
            P.Text(FString::Printf(TEXT("→ %s"),*Option.Name),FVector2D(X,Row.Max.Y-56.f*U),Face(EFace::Bold,18.f,F),LDBroadcast::White);
            P.Text(OneLine(Option.Line(Latest.Content),Face(EFace::Regular,16.f,F),250.f*U),FVector2D(X,Row.Max.Y-32.f*U),Face(EFace::Regular,16.f,F),LDBroadcast::Grey);
        }
    }
}

void ULDWorkshop::PaintBatches(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const double Now=UiNow();
    const auto Soft=[&P,U](const FBox2D& Box,const FLinearColor& Color)
    {
        TArray<FVector2D> Shape=RoundRect(Box,6.f*U);Shape.Pop();
        P.Fill(Shape,Color);
    };
    for(int32 Index=0;Index<L.Batches.Num();++Index)
    {
        const FBatch* Batch=BatchOf(Index);
        if(!Batch){continue;}
        const FBox2D Plate=L.Batches[Index];
        const bool bOpen=float(Plate.GetSize().Y)>FoldedBatch*U+1.f;
        const float Age=BatchAt<0.?1.f:FMath::Clamp(float((Now-BatchAt-Index*DealStagger)/DealTime),0.f,1.f);
        const float Saved=P.Opacity;P.Opacity*=1.f-FMath::Square(1.f-Age);
        // The first shown batch (the one 1/2/3 take) carries the ember rim.
        const bool bFirst=Index==0&&!Stashed.Contains(Batch->Offer);
        Glass::Panel(P,Plate,U,Shown0==FHit{EHit::Batch,Index,INDEX_NONE}?.45f:0.f);
        if(bFirst){Glass::Rim(P,Plate,U,1.5f,Glass::Ember.CopyWithNewOpacity(.75f));}
        // The head: the fold mark, the source and the kind.
        {
            const float Y=Plate.Min.Y+(bOpen?22.f:26.f)*U;
            float X=Plate.Min.X+12.f*U;
            PaintFold(P,FVector2D(X+5.f*U,Y),9.f*U,bOpen,Glass::Mist);X+=18.f*U;
            X+=float(P.Text(Batch->Source,FVector2D(X,Y),Face(EFace::Figure,22.f,F),Glass::Ice,FVector2D(0.,.5)).X)+6.f*U;
            P.Text(Batch->Kind,FVector2D(X,Y+1.f*U),Face(EFace::Bold,15.f,F),Glass::Mist,FVector2D(0.,.5));
        }
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Host!=Index){continue;}
            if(Each.Hit.Kind==EHit::Reroll)
            {
                const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,Ring.Rerolls<=0);
                PaintIcon(P,EIcon::Reroll,FVector2D(Each.Box.Min.X+11.f*U,Each.Box.GetCenter().Y-9.f*U),18.f*U,Ink);
                P.Text(FString::FromInt(Ring.Rerolls),FVector2D(Each.Box.Min.X+35.f*U,Each.Box.GetCenter().Y),Face(EFace::Figure,19.f,F),Ink,FVector2D(0.,.5));
            }
            else if(Each.Hit.Kind==EHit::Stash)
            {
                const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,false);
                PaintIcon(P,EIcon::Stash,Each.Box.GetCenter()-FVector2D(9.f,9.f)*U,18.f*U,Ink);
            }
            else if(Each.Hit.Kind==EHit::Option&&Batch->Options.IsValidIndex(Each.Hit.Index))
            {
                const FOption& Option=Batch->Options[Each.Hit.Index];
                const bool bHot=Shown0==Each.Hit||(bDragging&&DraggedOption==Each.Hit);
                if(bOpen)
                {
                    // An open batch: the number key (the first batch only), the tile with its target, the name and the effect.
                    Soft(Each.Box,Glass::Ice.CopyWithNewOpacity(bHot?.1f:.035f));
                    if(bHot){Glass::Rim(P,Each.Box,U,1.5f,Glass::Ice.CopyWithNewOpacity(.9f),6.f);}
                    if(bFirst){P.Text(FString::FromInt(Each.Hit.Index+1),Each.Box.Min+FVector2D(10.f,6.f)*U,Face(EFace::Figure,18.f,F),Glass::Dim);}
                    const FBox2D Tile=BoxAt(Each.Box.Min+FVector2D(58.f,14.f)*U,FVector2D(72.f,72.f)*U);
                    PaintTile(P,Tile,Option.IconId,Option.Name,Option.Form,Option.Id,ETile::Plain,Option.Target,true);
                    const float CX=float(Each.Box.GetCenter().X);
                    P.Text(OneLine(Option.Name,Face(EFace::Heavy,19.f,F),176.f*U),FVector2D(CX,Each.Box.Min.Y+98.f*U),Face(EFace::Heavy,19.f,F),Glass::Ice,FVector2D(.5,0.));
                    float Y=Each.Box.Min.Y+127.f*U;
                    for(const FString& Line:LDRingPaint::Wrap(Option.Text,Face(EFace::Regular,15.f,F),166.f*U,2))
                    {
                        P.Text(Line,FVector2D(CX,Y),Face(EFace::Regular,15.f,F),Glass::Mist,FVector2D(.5,0.));Y+=19.f*F;
                    }
                }
                else
                {
                    // A folded batch: a small tile and the name.
                    if(bHot){Soft(Each.Box,Glass::Ice.CopyWithNewOpacity(.1f));}
                    PaintTile(P,BoxAt(Each.Box.Min,FVector2D(40.f,40.f)*U),Option.IconId,Option.Name,Option.Form,Option.Id,bHot?ETile::Hot:ETile::Plain);
                    P.Text(OneLine(Option.Name,Face(EFace::Bold,15.f,F),54.f*U),FVector2D(Each.Box.Min.X+46.f*U,Each.Box.GetCenter().Y),Face(EFace::Bold,15.f,F),Glass::Ice,FVector2D(0.,.5));
                }
            }
        }
        P.Opacity=Saved;
    }
}

void ULDWorkshop::PaintLibrary(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!L.LibraryHead.bIsValid){return;}
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    PaintSectionHead(P,L.LibraryHead,U,F,bLibraryShown,Shown0.Kind==EHit::Library,EIcon::Tray,FString::FromInt(Ring.Hand.Num()));
    if(!bLibraryShown){return;}
    for(const FLayout::FGroupHead& Head:L.Groups)
    {
        P.Text(FString::Printf(TEXT("%s · %d"),*GroupTitle(Head.Group),Head.Count),FVector2D(Head.Box.Min.X+2.f*U,Head.Box.GetCenter().Y),
            Face(EFace::Bold,15.f,F),Glass::Dim,FVector2D(0.,.5));
    }
    // The cells first, then the marks over them.
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Hand||!Ring.Hand.IsValidIndex(Each.Hit.Index)){continue;}
        const FCard& Card=Ring.Hand[Each.Hit.Index];
        const bool bHeld=Card.Key==Selected;
        const bool bHot=Shown0==Each.Hit;
        const float Saved=P.Opacity;
        if(bDragging&&bHeld){P.Opacity*=.45f;}
        Glass::Panel(P,Each.Box,U,bHeld?1.f:bHot?.55f:0.f,7.f);
        const FBox2D Tile=BoxAt(FVector2D(Each.Box.GetCenter().X-27.f*U,Each.Box.Min.Y+8.f*U),FVector2D(54.f,54.f)*U);
        PaintTile(P,Tile,Card.IconId,Card.Name,Card.Form,Card.Definition,bDragging&&bHeld?ETile::Dim:ETile::Plain,Card.Target);
        if(Card.Copies>1){P.Text(FString::Printf(TEXT("×%d"),Card.Copies),FVector2D(Tile.Max.X+3.f*U,Tile.Max.Y+2.f*U),Face(EFace::Figure,15.f,F),Glass::Mist,FVector2D(0.,1.));}
        const FSlateFontInfo NameFont=Face(EFace::Bold,15.f,F);
        const FString Name=OneLine(Card.Name,NameFont,float(Each.Box.GetSize().X)-(Card.bFresh?22.f:12.f)*U);
        const FVector2D NameAt(Each.Box.GetCenter().X+(Card.bFresh?5.f*U:0.f),Each.Box.Max.Y-13.f*U);
        const float NameW=float(P.Text(Name,NameAt,NameFont,Glass::Ice,FVector2D(.5,.5)).X);
        // 新: an ember dot before the name.
        if(Card.bFresh){P.Fill(LDRingPaint::Arc(FVector2D(NameAt.X-NameW*.5f-7.f*U,NameAt.Y),3.f*U,0.f,345.f,23),Glass::Ember);}
        P.Opacity=Saved;
    }
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Mark&&Ring.Hand.IsValidIndex(Each.Hit.Index))
        {
            const FCard& Card=Ring.Hand[Each.Hit.Index];
            int32 Count=0;for(const FName Key:Card.Keys){Count+=Marked.Contains(Key)?1:0;}
            // A row of copies shows how many are marked; a single card shows a check. Unmarked, the box stays faint until
            // its card is pointed at.
            if(Count>0)
            {
                TArray<FVector2D> Box=RoundRect(Each.Box,5.f*U);Box.Pop();
                P.Fill(Box,Glass::Ember);
                if(Card.Keys.Num()>1){P.Text(FString::FromInt(Count),Each.Box.GetCenter(),Face(EFace::Figure,17.f,F),LDBroadcast::Ink,FVector2D(.5,.5));}
                else{PaintCheck(P,Each.Box.Min+FVector2D(4.f,4.f)*U,14.f*U,true,LDBroadcast::Ink);}
            }
            else
            {
                const bool bNear=Shown0==Each.Hit||Shown0==FHit{EHit::Hand,INDEX_NONE,Each.Hit.Index}||!Marked.IsEmpty();
                Glass::Rim(P,Each.Box,U,1.f,Glass::Ice.CopyWithNewOpacity(Shown0==Each.Hit?.9f:bNear?.45f:.16f),5.f);
            }
        }
        else if(Each.Hit.Kind==EHit::Sell||Each.Hit.Kind==EHit::Trade)
        {
            const bool bSell=Each.Hit.Kind==EHit::Sell;
            const bool bReady=bSell?!Marked.IsEmpty():Marked.Num()==LDProgression::CardTradeCount;
            const FString Label=bSell?FString::Printf(TEXT("卖出 +%lld"),LDProgression::CardSellPoints*Marked.Num())
                :FString::Printf(TEXT("三换一 %d/%d"),Marked.Num(),LDProgression::CardTradeCount);
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,!bReady,bSell?LDBroadcast::Gold:Glass::Ice,bReady);
            P.Text(Label,Each.Box.GetCenter(),Face(EFace::Bold,15.f,F),Ink,FVector2D(.5,.5));
        }
    }
}

void ULDWorkshop::PaintStatCell(FPainter& P,const FBox2D& Cell,int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)){return;}
    const float U=Layout.U,F=Layout.F;
    const FStat& Each=Ring.Stats[Stat];
    const bool bHot=Focus()==FHit{EHit::Stat,INDEX_NONE,Stat};
    const bool bWaiting=Ring.Unspent>0;
    const bool bCompact=float(Cell.GetSize().Y)<(StatCell-4.f)*U;
    // Points waiting warm every cell's rim (ember: something to do); the pointed cell's rim turns white.
    Glass::Panel(P,Cell,U,bHot?1.f:0.f,7.f);
    if(bWaiting&&!bHot){Glass::Rim(P,Cell,U,1.f,Glass::Ember.CopyWithNewOpacity(.4f),7.f);}
    // The server's confirmation: an ember ring that grows and fades.
    if(RingConfirmAt.IsValidIndex(Stat)&&RingConfirmAt[Stat]>=0.)
    {
        const float T=float((UiNow()-RingConfirmAt[Stat])/RingConfirmTime);
        if(T>=0.f&&T<1.f){Glass::Rim(P,Grow(Cell,4.f*U*T),U,1.5f,Glass::Ember.CopyWithNewOpacity(1.f-T),7.f+4.f*T);}
    }
    const float Row=float(Cell.Min.Y)+(bCompact?float(Cell.GetSize().Y)*.5f-2.f*U:25.f*U);
    PaintStatGlyph(P,Each.Id,Stat,FVector2D(Cell.Min.X+23.f*U,Row),22.f*U,bHot?Glass::Ice:Glass::Mist);
    P.Text(FString::FromInt(Each.Points),FVector2D(Cell.Max.X-12.f*U,Row),Face(EFace::Figure,28.f,F),Each.bKeystone?LDBroadcast::Gold:Glass::Ice,FVector2D(1.,.5));
    if(!bCompact)
    {
        const FSlateFontInfo Font=Face(EFace::Regular,15.f,F);
        P.Text(OneLine(Each.Name,Font,float(Cell.GetSize().X)-24.f*U),FVector2D(Cell.Min.X+12.f*U,Cell.Min.Y+47.f*U),Font,Glass::Mist,FVector2D(0.,.5));
    }
    // The keystone line: gold once reached; the next point previewed in ember while pointed at with points to spend.
    const int32 Threshold=FMath::Max(1,Ring.Keystone);
    const float X0=Cell.Min.X+12.f*U,X1=Cell.Max.X-12.f*U,Y=Cell.Max.Y-7.f*U;
    const float Now=FMath::Clamp(float(Each.Points)/Threshold,0.f,1.f);
    P.Stroke({FVector2D(X0,Y),FVector2D(X1,Y)},2.f*U,Glass::Ice.CopyWithNewOpacity(.1f));
    if(bHot&&bWaiting&&Now<1.f)
    {
        const float Next=FMath::Clamp(float(Each.Points+1)/Threshold,0.f,1.f);
        P.Stroke({FVector2D(FMath::Lerp(X0,X1,Now),Y),FVector2D(FMath::Lerp(X0,X1,Next),Y)},2.f*U,Glass::Ember);
    }
    if(Now>0.f){P.Stroke({FVector2D(X0,Y),FVector2D(FMath::Lerp(X0,X1,Now),Y)},2.f*U,Each.bKeystone?LDBroadcast::Gold:Glass::Mist);}
}

void ULDWorkshop::PaintStats(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Stat){PaintStatCell(P,Each.Box,Each.Hit.Index);}
        else if(Each.Hit.Kind==EHit::Respec)
        {
            // The respec is a rest service: dim outside a rest. The unspent points stand left of it.
            const bool bOff=!Ring.bShopOpen&&Latest.RestIndex==INDEX_NONE;
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Focus()==Each.Hit,bOff);
            PaintIcon(P,EIcon::Reset,Each.Box.GetCenter()-FVector2D(10.f,10.f)*U,20.f*U,Ink);
            P.Text(FString::Printf(TEXT("◆%lld"),Ring.Unspent),FVector2D(Each.Box.Min.X-12.f*U,Each.Box.GetCenter().Y),Face(EFace::Figure,28.f,F),
                Ring.Unspent>0?Glass::Ember:Glass::Dim,FVector2D(1.,.5));
        }
    }
}

void ULDWorkshop::PaintShop(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!L.ShopHead.bIsValid){return;}
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const float HeadEnd=PaintSectionHead(P,L.ShopHead,U,F,bShopShown,Shown0.Kind==EHit::ShopHead,EIcon::Bag,FString());
    // The death wait shows the shelf greyed: the shop opens in a rest.
    if(!Ring.bShopOpen){P.Text(TEXT("休息开放"),FVector2D(HeadEnd+4.f*U,L.ShopHead.GetCenter().Y),Face(EFace::Bold,15.f,F),Glass::Dim,FVector2D(0.,.5));}
    const float Saved=P.Opacity;
    if(!Ring.bShopOpen){P.Opacity*=.4f;}
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::ShopRefresh)
        {
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,!Ring.bShopOpen);
            PaintIcon(P,EIcon::Reroll,FVector2D(Each.Box.Min.X+10.f*U,Each.Box.GetCenter().Y-9.f*U),18.f*U,Ink);
            P.Text(FString::Printf(TEXT("◆%d"),Ring.RefreshPrice),FVector2D(Each.Box.Min.X+32.f*U,Each.Box.GetCenter().Y),Face(EFace::Figure,18.f,F),Ink,FVector2D(0.,.5));
            continue;
        }
        if(Each.Hit.Kind!=EHit::Shop||!Ring.Shop.IsValidIndex(Each.Hit.Index)){continue;}
        const FShopItem& Item=Ring.Shop[Each.Hit.Index];
        const bool bHot=Shown0==Each.Hit;
        const float ItemSaved=P.Opacity;
        if(Item.bSold){P.Opacity*=.35f;}
        Glass::Panel(P,Each.Box,U,bHot?1.f:0.f,7.f);
        const FBox2D Tile=BoxAt(Each.Box.Min+FVector2D(8.f,8.f)*U,FVector2D(42.f,42.f)*U);
        if(Item.Slot==FLDBuildCommand::ShopSkillPointSlot)
        {
            Glass::Rim(P,Tile,U,1.f,Glass::Ice.CopyWithNewOpacity(.45f),5.f);
            P.Text(TEXT("三选"),Tile.GetCenter()-FVector2D(0.,8.f*U),Face(EFace::Heavy,15.f,F),Glass::Ice,FVector2D(.5,.5));
            P.Text(TEXT("一"),Tile.GetCenter()+FVector2D(0.,9.f*U),Face(EFace::Heavy,15.f,F),Glass::Ice,FVector2D(.5,.5));
        }
        else{PaintTile(P,Tile,Item.IconId,Item.Name,LDHUD::CardFace(Item.Id,Latest.Content,Latest.Stats).Form,Item.Id,ETile::Plain);}
        const float TX=Each.Box.Min.X+62.f*U;
        const FString Price=Item.bSold?FString(TEXT("已买")):Diamonds(Item.Price);
        const FSlateFontInfo PriceFont=Face(EFace::Bold,16.f,F);
        const float TW=float(Each.Box.Max.X)-TX-WidthOf(Price,PriceFont)-22.f*U;
        P.Text(OneLine(Item.Name,Face(EFace::Bold,16.f,F),TW),FVector2D(TX,Each.Box.Min.Y+8.f*U),Face(EFace::Bold,16.f,F),Glass::Ice);
        P.Text(OneLine(Item.Note,Face(EFace::Regular,15.f,F),TW),FVector2D(TX,Each.Box.Min.Y+32.f*U),Face(EFace::Regular,15.f,F),Glass::Mist);
        P.Text(Price,FVector2D(Each.Box.Max.X-12.f*U,Each.Box.GetCenter().Y),PriceFont,Item.bSold?Glass::Dim:Glass::Ice,FVector2D(1.,.5));
        P.Opacity=ItemSaved;
    }
    P.Opacity=Saved;
}

void ULDWorkshop::PaintCard(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!L.Card.bIsValid){return;}
    const FInfo Info=InfoOf(Focus());
    if(Info.Name.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FBox2D Card=L.Card;
    // Denser glass than the wings: it floats over the world and carries the most text.
    {
        TArray<FVector2D> Under=RoundRect(Card,10.f*U);Under.Pop();
        P.Fill(Under,Glass::Deep.CopyWithNewOpacity(.55f));
    }
    Glass::Panel(P,Card,U,0.f,10.f);
    const float X=Card.Min.X+16.f*U,TextW=float(Card.GetSize().X)-50.f*U;
    float Y=Card.Min.Y+14.f*U;
    {
        const float NameW=float(P.Text(OneLine(Info.Name,Face(EFace::Heavy,22.f,F),TextW),FVector2D(X,Y),Face(EFace::Heavy,22.f,F),Glass::Ice).X);
        if(!Info.Kind.IsEmpty()){P.Text(Info.Kind,FVector2D(X+NameW+10.f*U,Y+5.f*F),Face(EFace::Bold,16.f,F),Glass::Mist);}
        Y+=36.f*F;
    }
    const FSlateFontInfo Body=Face(EFace::Regular,18.f,F);
    for(const FString& Gain:Info.Gains)
    {
        bool bFirst=true;
        for(const FString& Line:LDRingPaint::Wrap(Gain,Body,TextW,3))
        {
            if(bFirst){P.Text(TEXT("+"),FVector2D(X,Y),Face(EFace::Heavy,18.f,F),Glass::Ember);}
            P.Text(Line,FVector2D(X+18.f*U,Y),Body,Glass::Ice);Y+=25.f*F;bFirst=false;
        }
    }
    for(const FString& Cost:Info.Costs)
    {
        bool bFirst=true;
        for(const FString& Line:LDRingPaint::Wrap(Cost,Body,TextW,2))
        {
            if(bFirst){P.Fill(RectOf(FBox2D(FVector2D(X+1.f*U,Y+12.f*F),FVector2D(X+12.f*U,Y+15.f*F))),LDBroadcast::LiveRed);}
            P.Text(Line,FVector2D(X+18.f*U,Y),Body,Glass::Mist);Y+=25.f*F;bFirst=false;
        }
    }
    for(const FString& Line:LDRingPaint::Wrap(Info.Body,Body,TextW+18.f*U,5)){P.Text(Line,FVector2D(X,Y),Body,Glass::Ice.CopyWithNewOpacity(.88f));Y+=25.f*F;}
    if(!Info.Target.IsEmpty())
    {
        Y+=10.f*U;
        const float ArrowW=float(P.Text(TEXT("→ "),FVector2D(X,Y),Body,Glass::Ice).X);
        const FSlateFontInfo Key=Info.Target==TEXT("体")?Face(EFace::Heavy,16.f,F):Face(EFace::Figure,18.f,F);
        const FBox2D Chip(FVector2D(X+ArrowW,Y+2.f*F),FVector2D(X+ArrowW+WidthOf(Info.Target,Key)+12.f*U,Y+22.f*F));
        TArray<FVector2D> Cap=RoundRect(Chip,4.f*U);Cap.Pop();
        P.Fill(Cap,Glass::Ice);P.Text(Info.Target,Chip.GetCenter(),Key,LDBroadcast::Ink,FVector2D(.5,.5));
        Y+=26.f*F;
    }
    if(!Info.Delta.IsEmpty())
    {
        // 劲 35 → 43: the new number ember.
        FString From,To;
        if(Info.Delta.Split(TEXT("→"),&From,&To))
        {
            const float FromW=float(P.Text(From.TrimEnd()+TEXT("→"),FVector2D(X,Y),Body,Glass::Ice).X);
            P.Text(To.TrimStart(),FVector2D(X+FromW,Y),Face(EFace::Bold,18.f,F),Glass::Ember);
        }
        else{P.Text(Info.Delta,FVector2D(X,Y),Body,Glass::Ice);}
        Y+=25.f*F;
    }
    if(!Info.Extra.IsEmpty()){P.Text(OneLine(Info.Extra,Body,TextW),FVector2D(X,Y),Body,Glass::Ember);}
}

void ULDWorkshop::PaintClosed(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    // The chip: ◆N on orange and the stat key on white while points wait, then the banked batches' count on ink.
    if(L.Chip.bIsValid&&(Ring.Unspent>0||!Ring.Batches.IsEmpty()))
    {
        const bool bHot=Focus().Kind==EHit::Chip;
        float X=float(L.Chip.Min.X);
        const float Top=float(L.Chip.Min.Y),Bottom=float(L.Chip.Max.Y),Y=float(L.Chip.GetCenter().Y);
        if(Ring.Unspent>0)
        {
            const FString Points0=FString::Printf(TEXT("◆%lld"),Ring.Unspent);
            const FSlateFontInfo Big=Face(EFace::Figure,30.f,F);
            const float W=24.f*F+WidthOf(Points0,Big);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+W,Bottom))),LDBroadcast::Orange);
            P.Text(Points0,FVector2D(X+W*.5f,Y),Big,LDBroadcast::Ink,FVector2D(.5,.5));
            X+=W;
            const FString Key=RingKeyLabel(Latest.StatKey);
            const FSlateFontInfo KeyFont=Face(EFace::Bold,20.f,F);
            const float KW=16.f*F+WidthOf(Key,KeyFont);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+KW,Bottom))),LDBroadcast::White);
            P.Text(Key,FVector2D(X+KW*.5f,Y),KeyFont,LDBroadcast::Ink,FVector2D(.5,.5));
            X+=KW;
        }
        if(!Ring.Batches.IsEmpty())
        {
            const FString Count=FString::FromInt(Ring.Batches.Num());
            const FSlateFontInfo Big=Face(EFace::Figure,30.f,F);
            const float W=36.f*F+22.f*F+WidthOf(Count,Big);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+W,Bottom))),LDBroadcast::Ink.CopyWithNewOpacity(.9f));
            PaintIcon(P,EIcon::Stack,FVector2D(X+14.f*F,Y-11.f*F),22.f*F,LDBroadcast::White);
            P.Text(Count,FVector2D(X+44.f*F,Y),Big,LDBroadcast::White,FVector2D(0.,.5));
        }
        if(bHot){P.Fill(RectOf(FBox2D(FVector2D(L.Chip.Min.X,Bottom-3.f*U),FVector2D(L.Chip.Max.X,Bottom))),LDBroadcast::White);}
    }
    PaintRing(P);
    PaintFlies(P);
}

void ULDWorkshop::PaintRing(FPainter& P) const
{
    const FLayout& L=Layout;
    const bool bActive=IsRingActive();
    const float RawOpen=bPinnedRing&&bActive?1.f:RingOpenLinear;
    if((!bActive&&RawOpen<=0.f)||Ring.Stats.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FVector2D C=L.RingCentre;
    const int32 Count=Ring.Stats.Num();
    const float Step=360.f/Count;
    // 60-degree annular segments with 12-degree negative-space channels between them.
    const float HalfSpan=Step*.5f-6.f;
    const double Now=UiNow();
    const int32 PinnedStat=(!Pinned.IsNone()&&Pinned.Kind==EHit::Stat)?Pinned.Index:INDEX_NONE;
    const float OverallEase=bActive?(1.f-FMath::Pow(1.f-RawOpen,3.f)):(RawOpen*RawOpen*(3.f-2.f*RawOpen));
    if(OverallEase<=.002f){return;}
    const float SavedOpacity=P.Opacity;
    P.Opacity*=OverallEase;

    // Smoked glass lit from above: a cool deep tone that lifts toward the light, a warm accent only where the player acts.
    const FLinearColor GlassDeep=FLinearColor(FColor(0x07,0x0B,0x10));
    const FLinearColor GlassLift=FLinearColor(FColor(0x26,0x31,0x3C));
    const FLinearColor Shade=FLinearColor(FColor(0x02,0x04,0x07));
    const FLinearColor Ice=FLinearColor(FColor(0xF4,0xF7,0xFA));
    const FLinearColor Mist=FLinearColor(FColor(0xB4,0xBF,0xC9));
    const FLinearColor Dim=FLinearColor(FColor(0x7C,0x89,0x95));
    const FLinearColor Ember=FLinearColor(FColor(0xFF,0x7A,0x2E));
    const FLinearColor Flare=FLinearColor(FColor(0xFF,0xB0,0x6A));
    const FLinearColor Gold=LDBroadcast::Gold;
    // How much a point faces the light (straight up): 1 at the top of the ring, 0 at the bottom.
    const auto LightAt=[&C](FVector2D At)
    {
        const FVector2D D=(At-C).GetSafeNormal();
        return .5f+.5f*float(-D.Y);
    };
    // Text and glyphs carry a soft drop shadow so the glass can stay light over bright ground.
    const auto Lit=[&P,U](const FString& Text,FVector2D At,const FSlateFontInfo& Font,const FLinearColor& Ink,FVector2D Align)
    {
        P.Text(Text,At+FVector2D(0.,1.3f*U),Font,FLinearColor(0.f,0.f,0.f,.62f*Ink.A),Align);
        return P.Text(Text,At,Font,Ink,Align);
    };

    float AnyHover=0.f;
    int32 DominantStat=INDEX_NONE;
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const float H=PinnedStat==Stat?1.f:(RingHover.IsValidIndex(Stat)?RingHover[Stat]:0.f);
        if(H>AnyHover){AnyHover=H;DominantStat=Stat;}
    }
    const int32 Threshold=FMath::Max(1,Ring.Keystone);

    // 0. Contact shadow only under the hub lens; the channels between petals stay open to the world.
    {
        const float S=FMath::Lerp(.8f,1.f,OverallEase);
        const FLinearColor Clear=Shade.CopyWithNewOpacity(0.f);
        const float RHubShade=(RingHub+12.f)*U*S;
        P.FillShaded(LDRingPaint::Arc(C,RHubShade,0.f,355.f,48),[&](FVector2D At)
        {
            return float(FVector2D::Distance(At,C))<2.f?Shade.CopyWithNewOpacity(.30f):Clear;
        });
    }

    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const FStat& Each=Ring.Stats[Stat];
        const float StaggerT=bActive?FMath::Clamp((RawOpen-Stat*.038f)/.84f,0.f,1.f):RawOpen;
        const float SectorEase=bActive?(1.f-FMath::Pow(1.f-StaggerT,3.f)):OverallEase;
        if(SectorEase<=.005f){continue;}
        const float SectorScale=FMath::Lerp(bActive?.70f:.80f,1.f,SectorEase);
        // Each petal unfurls a few degrees as it opens (drawing only; the hit test keeps the resting angles).
        const float Swirl=(bActive?-9.f:5.f)*(1.f-SectorEase);
        const float H=PinnedStat==Stat?1.f:(RingHover.IsValidIndex(Stat)?RingHover[Stat]:0.f);
        const float Lift=4.f*H*U;
        const float R0=RingInner*U*SectorScale+Lift*.5f;
        const float R1=RingOuter*U*SectorScale+Lift;
        const float CentreDeg=Stat*Step+Swirl;
        const float A0=CentreDeg-HalfSpan,A1=CentreDeg+HalfSpan;
        const int32 Confirmed=ConfirmedStatPoints(Stat);
        const bool bKeystone=Confirmed>=Threshold;
        const bool bInFlight=Each.Points>Confirmed;
        const int32 DisplayPts=bInFlight?Each.Points:Confirmed;
        const bool bQuiet=DisplayPts==0&&!bKeystone;
        const float ConfirmAge=(RingConfirmAt.IsValidIndex(Stat)&&RingConfirmAt[Stat]>=0.)?float((Now-RingConfirmAt[Stat])/RingConfirmTime):-1.f;
        const float ConfirmPulse=(ConfirmAge>=0.f&&ConfirmAge<1.f)?FMath::Sin(ConfirmAge*PI)*(1.f-ConfirmAge*.35f):0.f;
        const float UnlockAge=(RingKeystoneAt.IsValidIndex(Stat)&&RingKeystoneAt[Stat]>=0.)?float((Now-RingKeystoneAt[Stat])/RingKeystoneTime):-1.f;
        const float SectorLight=LightAt(LDRingPaint::Polar(C,R1,CentreDeg));

        const float SectorSaved=P.Opacity;
        P.Opacity*=SectorEase*FMath::Lerp(1.f-.18f*AnyHover,1.f,H);

        const TArray<FVector2D> InnerArc=LDRingPaint::Arc(C,R0,A0,A1,20);
        const TArray<FVector2D> OuterArc=LDRingPaint::Arc(C,R1,A0,A1,20);

        // 1. A thin feathered shadow hugging each petal's rim, and warm light spill outside the hovered one.
        {
            const FLinearColor Dark=Shade.CopyWithNewOpacity(.16f),Clear=Shade.CopyWithNewOpacity(0.f);
            P.Band(OuterArc,LDRingPaint::Arc(C,R1+9.f*U,A0,A1,20),[&](FVector2D At)
            {
                return float(FVector2D::Distance(At,C))<R1+1.f?Dark:Clear;
            });
        }
        if(H>.01f)
        {
            const float Glow=(14.f+4.f*ConfirmPulse)*U;
            const FLinearColor Hot=Ember.CopyWithNewOpacity(.30f*H+.18f*ConfirmPulse),Cold=Ember.CopyWithNewOpacity(0.f);
            P.Band(OuterArc,LDRingPaint::Arc(C,R1+Glow,A0-1.5f,A1+1.5f,20),[&](FVector2D At)
            {
                return float(FVector2D::Distance(At,C))<R1+1.f?Hot:Cold;
            });
        }

        // 2. Smoked glass body: one clean dark tint (no grey lift that muddies over sand), lit by a faint sheen toward the
        // light and the rim; the hovered petal gathers an ember glow at its outer edge.
        P.Band(InnerArc,OuterArc,[&](FVector2D At)
        {
            const float Out=FMath::Clamp((float(FVector2D::Distance(At,C))-R0)/FMath::Max(1.f,R1-R0),0.f,1.f);
            FLinearColor Ink=LDRingPaint::Mix(GlassDeep,GlassLift,.10f+.22f*Out*LightAt(At));
            Ink.A=FMath::Lerp(.46f+.08f*Out,.64f+.06f*Out,H);
            return Ink;
        });
        if(H>.01f)
        {
            P.Band(InnerArc,OuterArc,[&](FVector2D At)
            {
                const float Out=FMath::Clamp((float(FVector2D::Distance(At,C))-R0)/FMath::Max(1.f,R1-R0),0.f,1.f);
                return Ember.CopyWithNewOpacity(.24f*H*Out*Out);
            });
        }
        if(ConfirmPulse>0.f)
        {
            P.Band(InnerArc,OuterArc,[&](FVector2D At)
            {
                const float Out=FMath::Clamp((float(FVector2D::Distance(At,C))-R0)/FMath::Max(1.f,R1-R0),0.f,1.f);
                return Flare.CopyWithNewOpacity(.16f*ConfirmPulse*Out);
            });
        }
        if(UnlockAge>=0.f&&UnlockAge<1.f)
        {
            const float Wash=(1.f-UnlockAge)*(1.f-UnlockAge)*.22f;
            P.Band(InnerArc,OuterArc,[&](FVector2D){return Gold.CopyWithNewOpacity(Wash);});
        }

        // 3. Glass edges: a light-catching outer rim (brightest where it faces the light), a faint inner bevel and hairline sides.
        {
            const float RimA=FMath::Lerp(.10f+.26f*SectorLight,.96f,H);
            const FLinearColor RimInk=bKeystone&&H<.5f?Gold.CopyWithNewOpacity(FMath::Lerp(.55f,.96f,H)):Ice.CopyWithNewOpacity(RimA);
            P.Stroke(OuterArc,FMath::Lerp(1.f,1.8f,H)*U,RimInk,false);
            P.Stroke(LDRingPaint::Arc(C,R1-2.2f*U,A0+1.f,A1-1.f,20),1.f*U,Ice.CopyWithNewOpacity((.05f+.07f*SectorLight)*(1.f-.5f*H)),false);
            P.Stroke(InnerArc,1.f*U,Ice.CopyWithNewOpacity(FMath::Lerp(.07f,.38f,H)),false);
            const FLinearColor Side=Ice.CopyWithNewOpacity(FMath::Lerp(.06f,.30f,H));
            P.Stroke({InnerArc[0],OuterArc[0]},1.f*U,Side,false);
            P.Stroke({InnerArc.Last(),OuterArc.Last()},1.f*U,Side,false);
        }

        // 4. One keystone arc per stat, floating just outside its petal: a dark underlay keeps it legible on bright ground.
        {
            const float RArc=RingArcRadius*U*SectorScale+Lift;
            const float ArcHalf=HalfSpan-6.f;
            const float ArcA0=CentreDeg-ArcHalf,ArcSpan=ArcHalf*2.f;
            const float ArcW=FMath::Lerp(2.2f,2.8f,H)*U;
            const TArray<FVector2D> Track=LDRingPaint::Arc(C,RArc,ArcA0,ArcA0+ArcSpan,18);
            P.Stroke(Track,ArcW+1.6f*U,Shade.CopyWithNewOpacity(.20f),false);
            P.Stroke(Track,ArcW,Ice.CopyWithNewOpacity(.26f+.10f*H),false);
            const float ShownPts=RingShownPoints.IsValidIndex(Stat)?RingShownPoints[Stat]:float(Confirmed);
            const float FillFrac=FMath::Clamp(ShownPts/float(Threshold),0.f,1.f);
            const float FillEnd=ArcA0+ArcSpan*FillFrac;
            if(FillFrac>.008f)
            {
                const FLinearColor Head=bKeystone?Gold:LDRingPaint::Mix(Ice,FLinearColor::White,ConfirmPulse);
                const FLinearColor Tail=bKeystone?Gold.CopyWithNewOpacity(.85f):Ice.CopyWithNewOpacity(.70f);
                P.Stroke(LDRingPaint::Arc(C,RArc,ArcA0,FillEnd,14),ArcW,Tail,false,Head);
            }
            const int32 PreviewExtra=(H>.05f&&Ring.Unspent>0)?RingAllocateStep(Stat):0;
            const float PreviewFrac=FMath::Clamp(float(Each.Points+PreviewExtra)/float(Threshold),0.f,1.f);
            float TipDeg=FillEnd;
            if(PreviewFrac>FillFrac+.008f)
            {
                const float Alpha=FMath::Max(bInFlight?.95f:0.f,.92f*H);
                if(Alpha>.02f)
                {
                    TipDeg=ArcA0+ArcSpan*PreviewFrac;
                    P.Stroke(LDRingPaint::Arc(C,RArc,FillEnd,TipDeg,10),ArcW,Ember.CopyWithNewOpacity(Alpha),false);
                }
            }
            // A small lit bead rides the leading end of the arc.
            if((FillFrac>.008f||TipDeg>FillEnd+.1f)&&!bKeystone)
            {
                const FVector2D Bead=LDRingPaint::Polar(C,RArc,TipDeg);
                const bool bWarm=TipDeg>FillEnd+.1f;
                const FLinearColor BeadInk=bWarm?Ember:Ice;
                const float BR=(2.4f+1.f*H+1.2f*ConfirmPulse)*U;
                P.FillShaded(LDRingPaint::Arc(Bead,BR*3.2f,0.f,345.f,24),[&](FVector2D At)
                {
                    return float(FVector2D::Distance(At,Bead))<1.f?BeadInk.CopyWithNewOpacity(.42f):BeadInk.CopyWithNewOpacity(0.f);
                });
                P.Fill(LDRingPaint::Arc(Bead,BR,0.f,345.f,16),BeadInk);
            }
            if(UnlockAge>=0.f&&UnlockAge<1.f)
            {
                const float WaveEase=1.f-FMath::Pow(1.f-UnlockAge,3.f);
                const float Fade=(1.f-UnlockAge)*(1.f-UnlockAge);
                P.Stroke(LDRingPaint::Arc(C,RArc+14.f*U*WaveEase,ArcA0-4.f,ArcA0+ArcSpan+4.f,18),2.f*U,Gold.CopyWithNewOpacity(.85f*Fade),false);
            }
        }

        // 5. Content: the glyph and the figure lead, the stat name whispers below.
        {
            const FVector2D Node=LDRingPaint::Polar(C,(R0+R1)*.5f,CentreDeg);
            const float Pop=1.f+.06f*H;
            const float TopY=float(Node.Y)-8.f*U*SectorScale;
            const FLinearColor GlyphInk=bKeystone?Gold:(bQuiet?LDRingPaint::Mix(Dim,Ice,H*.8f):Ice);
            const FVector2D GlyphAt(float(Node.X)-15.f*U*SectorScale,TopY);
            const float GlyphSize=22.f*U*SectorScale*Pop;
            PaintStatGlyph(P,Each.Id,Stat,GlyphAt+FVector2D(0.,1.3f*U),GlyphSize,FLinearColor(0.f,0.f,0.f,.55f));
            PaintStatGlyph(P,Each.Id,Stat,GlyphAt,GlyphSize,GlyphInk);

            const FSlateFontInfo PtsFont=Face(EFace::Figure,28.f*Pop*(1.f+.20f*ConfirmPulse),F);
            const FLinearColor PtsInk=bInFlight?Ember:bKeystone?Gold:bQuiet?LDRingPaint::Mix(Dim,Ice,H*.8f):Ice;
            Lit(FString::FromInt(DisplayPts),FVector2D(float(Node.X)+14.f*U*SectorScale,TopY),PtsFont,PtsInk,FVector2D(.5,.5));
            Lit(Each.Name,FVector2D(float(Node.X),float(Node.Y)+17.f*U*SectorScale),Face(EFace::Regular,13.5f,F),
                LDRingPaint::Mix(Mist,Ice,H).CopyWithNewOpacity(FMath::Lerp(.82f,1.f,H)),FVector2D(.5,.5));
        }

        P.Opacity=SectorSaved;
    }

    // 6. Hub: a small glass lens holding only what is left to spend, ringed in ember while points wait.
    {
        const float HubAge=RingHubConfirmAt>=0.?float((Now-RingHubConfirmAt)/RingConfirmTime):-1.f;
        const float HubPulse=(HubAge>=0.f&&HubAge<1.f)?FMath::Sin(HubAge*PI)*(1.f-HubAge*.35f):0.f;
        const float HubScale=FMath::Lerp(bActive?.72f:.82f,1.f,OverallEase)*(1.f+.05f*HubPulse);
        const float RHub=RingHub*U*HubScale;
        const bool bPoints=Ring.Unspent>0;
        P.FillShaded(LDRingPaint::Arc(C,RHub,0.f,354.f,48),[&](FVector2D At)
        {
            const float Out=FMath::Clamp(float(FVector2D::Distance(At,C))/FMath::Max(1.f,RHub),0.f,1.f);
            FLinearColor Ink=LDRingPaint::Mix(GlassLift,GlassDeep,.55f+.45f*Out);
            Ink.A=.74f;
            return Ink;
        });
        // A specular sliver across the top of the lens.
        P.Stroke(LDRingPaint::Arc(C,RHub-2.4f*U,-58.f,58.f,20),1.2f*U,Ice.CopyWithNewOpacity(.16f),false,Ice.CopyWithNewOpacity(.02f));
        const TArray<FVector2D> HubRing=LDRingPaint::Arc(C,RHub,0.f,360.f,64);
        if(bPoints)
        {
            const float GlowR=(9.f+8.f*HubPulse)*U;
            const FLinearColor Hot=Ember.CopyWithNewOpacity(.26f+.30f*HubPulse),Cold=Ember.CopyWithNewOpacity(0.f);
            P.Band(HubRing,LDRingPaint::Arc(C,RHub+GlowR,0.f,360.f,64),[&](FVector2D At)
            {
                return float(FVector2D::Distance(At,C))<RHub+1.f?Hot:Cold;
            });
            P.Stroke(HubRing,1.6f*U,LDRingPaint::Mix(Ember,Flare,HubPulse).CopyWithNewOpacity(.95f),true);
        }
        else
        {
            P.Stroke(HubRing,1.f*U,Ice.CopyWithNewOpacity(.18f),true);
        }
        if(HubAge>=0.f&&HubAge<1.f)
        {
            const float Wave=1.f-FMath::Pow(1.f-HubAge,3.f);
            P.Stroke(LDRingPaint::Arc(C,RHub+16.f*U*Wave,0.f,360.f,64),1.4f*U,Flare.CopyWithNewOpacity(.7f*(1.f-HubAge)),true);
        }
        const FString UnspentText=FString::Printf(TEXT("%lld"),Ring.Unspent);
        const FSlateFontInfo NumFont=Face(EFace::Figure,32.f*(1.f+.12f*HubPulse),F);
        const FVector2D NumSize=LDRingPaint::Measure(UnspentText,NumFont);
        const float Gem=4.4f*U*HubScale;
        const float TotalW=Gem*2.f+5.f*U+float(NumSize.X);
        const FVector2D GemAt(float(C.X)-TotalW*.5f+Gem,float(C.Y));
        P.Fill({GemAt+FVector2D(0.,-Gem),GemAt+FVector2D(Gem,0.),GemAt+FVector2D(0.,Gem),GemAt+FVector2D(-Gem,0.)},bPoints?Ember:Dim);
        Lit(UnspentText,FVector2D(float(C.X)+TotalW*.5f,float(C.Y)),NumFont,bPoints?Ice:Dim,FVector2D(1.,.5));
    }

    // 7. Hover detail: no box and no frame. A feathered shadow pool, a leader from the petal, an ember spine and the gains.
    if(bActive&&L.RingCallout.bIsValid&&DominantStat!=INDEX_NONE)
    {
        const float CalloutAlpha=PinnedStat==DominantStat?1.f:(RingHover.IsValidIndex(DominantStat)?RingHover[DominantStat]:0.f);
        if(CalloutAlpha>.04f)
        {
            const float CalloutSaved=P.Opacity;
            P.Opacity*=CalloutAlpha;
            const bool bOnRight=L.RingCallout.GetCenter().X>=C.X;
            const float Side=bOnRight?1.f:-1.f;
            const FVector2D Offset(Side*6.f*(1.f-CalloutAlpha)*U,0.f);
            const FBox2D Box(L.RingCallout.Min+Offset,L.RingCallout.Max+Offset);
            const FRingCallout Callout=BuildRingCallout(DominantStat);

            // Feathered shadow pool behind the text: soft on every side, never a panel.
            {
                const float Feather=24.f*U,Radius=14.f*U;
                const TArray<FVector2D> Core=RoundRect(Box,Radius);
                const TArray<FVector2D> Halo=RoundRect(Grow(Box,Feather),Radius+Feather);
                const FLinearColor Pool=GlassDeep.CopyWithNewOpacity(.56f),Clear=GlassDeep.CopyWithNewOpacity(0.f);
                TArray<FVector2D> Open=Core;Open.Pop(EAllowShrinking::No);
                P.Fill(Open,Pool);
                const FBox2D Inner=Grow(Box,.5f*U);
                P.Band(Core,Halo,[&](FVector2D At){return Inner.IsInsideOrOn(At)?Pool:Clear;});
            }

            // Leader: from a bead on the petal's rim, an elbow into the spine.
            const float SpineX=bOnRight?float(Box.Min.X)+CalloutPadX*.5f*U:float(Box.Max.X)-CalloutPadX*.5f*U;
            const float Top=float(Box.Min.Y)+CalloutPadY*U;
            const float HeadMid=Top+CalloutHeadRow*.5f*F;
            {
                const float AttachDeg=DominantStat==0?Side*24.f:DominantStat*Step;
                const float Lift=4.f*U;
                const FVector2D Root=LDRingPaint::Polar(C,(RingArcRadius+6.f)*U+Lift,AttachDeg);
                if((Root.X>=C.X)==bOnRight)
                {
                    const FVector2D Elbow(SpineX-Side*14.f*U,HeadMid);
                    P.Stroke({Root,Elbow,FVector2D(SpineX-Side*3.f*U,HeadMid)},1.2f*U,Ice.CopyWithNewOpacity(.55f),false);
                    P.Fill(LDRingPaint::Arc(Root,2.4f*U,0.f,345.f,14),Ice.CopyWithNewOpacity(.9f));
                }
            }
            const float GainsBottom=Top+(CalloutHeadRow+Callout.Gains.Num()*CalloutGainRow)*F;
            P.Stroke({FVector2D(SpineX,Top+2.f*U),FVector2D(SpineX,GainsBottom)},2.f*U,Ember.CopyWithNewOpacity(.95f),false,Ember.CopyWithNewOpacity(.15f));

            const float TextX=bOnRight?SpineX+12.f*U:float(Box.Min.X)+CalloutPadX*U;
            const float TextW=float(Box.Max.X)-TextX-(bOnRight?CalloutPadX*U:CalloutPadX*.5f*U+10.f*U);
            float Y=Top;
            {
                const FSlateFontInfo NameFont=Face(EFace::Bold,16.f,F);
                const FSlateFontInfo FigFont=Face(EFace::Figure,18.f,F);
                float X=TextX;
                X+=float(Lit(Callout.StatName,FVector2D(X,Y+CalloutHeadRow*.5f*F),NameFont,Ice,FVector2D(0.,.5)).X)+8.f*U;
                X+=float(Lit(Callout.FromPoints,FVector2D(X,Y+CalloutHeadRow*.5f*F),FigFont,Mist,FVector2D(0.,.5)).X);
                if(!Callout.ToPoints.IsEmpty()){Lit(Callout.ToPoints,FVector2D(X,Y+CalloutHeadRow*.5f*F),FigFont,Ember,FVector2D(0.,.5));}
                Y+=CalloutHeadRow*F;
            }
            const FSlateFontInfo AmtFont=Face(EFace::Figure,23.f,F);
            const FSlateFontInfo LblFont=Face(EFace::Regular,14.f,F);
            const bool bGain=!Callout.ToPoints.IsEmpty();
            for(const FRingGainRow& Row:Callout.Gains)
            {
                const float Mid=Y+CalloutGainRow*.5f*F;
                const float AmtW=float(Lit(Row.Amount,FVector2D(TextX,Mid),AmtFont,bGain?Ember:Ice,FVector2D(0.,.5)).X);
                if(!Row.Label.IsEmpty()){Lit(Row.Label,FVector2D(TextX+AmtW+9.f*U,Mid+1.f*F),LblFont,Mist,FVector2D(0.,.5));}
                Y+=CalloutGainRow*F;
            }
            Y+=CalloutDivider*.5f*U;
            P.Stroke({FVector2D(TextX,Y),FVector2D(TextX+FMath::Min(TextW,180.f*U),Y)},1.f*U,Ice.CopyWithNewOpacity(.18f),false,Ice.CopyWithNewOpacity(0.f));
            Y+=CalloutDivider*.5f*U;
            {
                const FSlateFontInfo KsFont=Face(EFace::Bold,13.f,F);
                Lit(OneLine(Callout.KeystoneHead,KsFont,TextW),FVector2D(TextX,Y+CalloutKsRow*.5f*F),KsFont,
                    Callout.bKeystoneActive?Gold:Mist,FVector2D(0.,.5));
                Y+=CalloutKsRow*F;
            }
            if(!Callout.KeystoneRule.IsEmpty())
            {
                const FSlateFontInfo RuleFont=Face(EFace::Regular,12.5f,F);
                for(const FString& Line:LDRingPaint::Wrap(Callout.KeystoneRule,RuleFont,CalloutRuleWrap*U,2))
                {
                    Lit(Line,FVector2D(TextX,Y+CalloutRuleRow*.5f*F),RuleFont,Dim,FVector2D(0.,.5));
                    Y+=CalloutRuleRow*F;
                }
            }
            P.Opacity=CalloutSaved;
        }
    }

    P.Opacity=SavedOpacity;
}

void ULDWorkshop::PaintFlies(FPainter& P) const
{
    const FLayout& L=Layout;
    if(Flies.IsEmpty()||!L.Chip.bIsValid){return;}
    const float U=L.U,F=L.F;
    const double Now=UiNow();
    const FVector2D To(L.Chip.Min.X+30.f*U,L.Chip.GetCenter().Y);
    double Landed=-1.;
    for(const FFly& Each:Flies)
    {
        const float T=float((Now-Each.At)/FlyTime);
        if(T>=1.f){Landed=FMath::Max(Landed,Each.At+FlyTime);continue;}
        if(T<0.f){continue;}
        // A rising arc from above the own character, slow at first; it shrinks and fades on the way in.
        const FVector2D From=(Each.From.X>=0.?Each.From/L.K:L.Size*.5)-FVector2D(0.,90.f*U);
        const FVector2D Control(From.X+(To.X-From.X)*.25,FMath::Min(From.Y,To.Y)-180.f*U);
        const double E=double(T)*T;
        const FVector2D At=From*((1.-E)*(1.-E))+Control*(2.*(1.-E)*E)+To*(E*E);
        const float Saved=P.Opacity;
        P.Opacity*=T<.6f?1.f:1.f-(T-.6f)/.4f;
        const FSlateFontInfo Font=Face(EFace::Heavy,34.f*(1.f-.45f*float(E)),F);
        const FString Text=FString::Printf(TEXT("+%lld 点"),Each.Gain);
        P.Text(Text,At+FVector2D(2.f,2.f)*U,Font,LDBroadcast::Ink,FVector2D(.5,.5));
        P.Text(Text,At,Font,LDBroadcast::Gold,FVector2D(.5,.5));
        P.Opacity=Saved;
    }
    // The chip flashes once the points land.
    const float Since=Landed<0.?-1.f:float((Now-Landed)/FlashTime);
    if(Since>=0.f&&Since<1.f)
    {
        const float Grow=8.f*U*Since;
        Frame(P,FBox2D(L.Chip.Min-FVector2D(Grow,Grow),L.Chip.Max+FVector2D(Grow,Grow)),3.f*U,LDBroadcast::Orange.CopyWithNewOpacity(1.f-Since));
    }
}

int32 ULDWorkshop::PaintGround(const FGeometry& Geometry,FSlateWindowElementList& Elements,int32 Layer) const
{
    if(!Ring.bValid||!Latest.bShown){return Layer;}
    const float Open=OpenAmount();
    if(Open<=0.f){return Layer;}
    // Side scrims (56% at the edge, 34% at 600 design px, clear by 720) and the bottom scrim (58% at the edge, clear by 320),
    // combined as layers of ink: enough to seat the glass, light enough to keep the world in view; never over a HUD surface
    // (this layer is under them).
    FPainter P(Elements,Geometry,Layer);
    P.Opacity=Open;
    const float U=Layout.U;
    const FVector2D Size=Geometry.GetLocalSize();
    const auto Side=[](float X){return X<600.f?FMath::Lerp(.56f,.34f,X/600.f):X<720.f?FMath::Lerp(.34f,0.f,(X-600.f)/120.f):0.f;};
    const int32 Columns=48;
    TArray<FVector2D> Top,Bottom;
    const int32 Rows=8;
    for(int32 Row=0;Row<Rows;++Row)
    {
        Top.Reset();Bottom.Reset();
        for(int32 Column=0;Column<=Columns;++Column)
        {
            const float X=float(Size.X)*Column/Columns;
            Top.Add(FVector2D(X,float(Size.Y)*Row/Rows));Bottom.Add(FVector2D(X,float(Size.Y)*(Row+1)/Rows));
        }
        P.Band(Top,Bottom,[&](FVector2D At)
        {
            const float Edge0=FMath::Max(Side(float(At.X)/U),Side(float(Size.X-At.X)/U));
            const float Low=FMath::Clamp(.58f*(1.f-float(Size.Y-At.Y)/(320.f*U)),0.f,.58f);
            return LDBroadcast::Ink.CopyWithNewOpacity(1.f-(1.f-Edge0)*(1.f-Low));
        });
    }
    return P.Layer;
}

int32 ULDWorkshop::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    Layer=Super::NativePaint(Args,Geometry,Culling,Elements,Layer,Style,bEnabled);
    if(!Ring.bValid||!Latest.bShown){return Layer;}
    FPainter P(Elements,Geometry,Layer);
    const float Open=OpenAmount();
    if(Open>0.f&&Layout.Left.bIsValid)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_PaintOpen);
        P.Opacity=Open;
        PaintLeft(P);
        PaintStats(P);
        PaintBatches(P);
        PaintLibrary(P);
        PaintShop(P);
        // The dragged card or option under the pointer, tilted like a lifted card.
        if(bDragging&&FSlateApplication::IsInitialized())
        {
            const FCard* Held=SelectedCard();
            const FOption* Option=OptionOf(DraggedOption);
            if(Held||Option)
            {
                const float Z=64.f*Layout.U;
                const FVector2D At=GetCachedGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
                PaintTile(P,BoxAt(At-FVector2D(Z*.5f,Z*.5f),FVector2D(Z,Z)),Held?Held->IconId:Option->IconId,Held?Held->Name:Option->Name,
                    Held?Held->Form:Option->Form,Held?Held->Definition:Option->Id,ETile::Ghost);
            }
        }
        // The element chooser over the left wing's header.
        if(Storage.IsValid()&&Storage->IsChoosing())
        {
            const TArray<ELDDemoElement> Elements2=Storage->ChooserElements();
            const float F=Layout.F,U=Layout.U;
            float X=Layout.Left.Min.X;
            const float Y=(HeadTop-44.f)*U;
            P.Text(TEXT("选一种元素"),FVector2D(X,Y+15.f*U),Face(EFace::Heavy,20.f,F),LDBroadcast::White,FVector2D(0.,.5));
            X+=130.f*U;
            for(int32 Index=0;Index<Elements2.Num();++Index)
            {
                const FBox2D Button(FVector2D(X,Y),FVector2D(X+60.f*U,Y+30.f*U));
                P.Fill(Lean(Button,7.f*U,7.f*U),ElementInk(Elements2[Index]));
                P.Text(LDHUD::ElementName(Elements2[Index]),Button.GetCenter(),Face(EFace::Heavy,20.f,F),LDBroadcast::Ink,FVector2D(.5,.5));
                X+=68.f*U;
            }
        }
        PaintCard(P);
    }
    if(!IsOpen())
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_PaintClosed);
        P.Opacity=1.f;
        PaintClosed(P);
    }
    return P.Layer;
}

// ---- the ground layer ----------------------------------------------------------------------------------------------------

TSharedRef<SWidget> ULDWorkshopGround::RebuildWidget()
{
    if(!WidgetTree->RootWidget)
    {
        UCanvasPanel* Root=WidgetTree->ConstructWidget<UCanvasPanel>();
        Root->SetVisibility(ESlateVisibility::HitTestInvisible);
        WidgetTree->RootWidget=Root;
        SetVisibility(ESlateVisibility::HitTestInvisible);
    }
    return Super::RebuildWidget();
}
int32 ULDWorkshopGround::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    Layer=Super::NativePaint(Args,Geometry,Culling,Elements,Layer,Style,bEnabled);
    const ULDWorkshop* Owner=Page.Get();
    return Owner?Owner->PaintGround(Geometry,Elements,Layer):Layer;
}
