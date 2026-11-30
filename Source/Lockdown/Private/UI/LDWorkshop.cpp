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
constexpr float HeadTop=134.f;        // the left wing's 构筑 header
constexpr float TableTop=186.f;       // the first table row
constexpr float TabTop=138.f;         // the right wing's page tabs
constexpr float PageTop=196.f;        // the right wing's first row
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
constexpr float LibraryRow=62.f;
constexpr float LibraryPitch=68.f;
constexpr float StatRow=48.f;
constexpr float StatPitch=54.f;
constexpr float ShopTop=530.f;
constexpr float ShopRow=58.f;
constexpr float ShopPitch=66.f;
constexpr float HoverWidth=290.f;
constexpr float GroupHead=26.f;        // a library group's heading
constexpr float OutletRow=48.f;        // the outlet bar under the library
constexpr float RingInner=92.f;        // the field's stat ring
constexpr float RingOuter=330.f;
constexpr int32 RingBurst=5;           // a right click on a wedge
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
FBox2D BoxAt(FVector2D Min,FVector2D Size){return FBox2D(Min,Min+Size);}
// The place of the rule on a skill row (after its element copies), or INDEX_NONE when the row holds only one kind.
int32 RuleAfter(const FHost& Host)
{
    int32 Elements=0,Others=0;
    for(const FCard& Card:Host.Cards){(Card.Group==ECardGroup::Element?Elements:Others)+=Card.Copies;}
    return Elements>0&&Others>0?Elements:INDEX_NONE;
}
// The library's group headings: one per run of a group.
int32 HandGroups(const TArray<FCard>& Hand)
{
    int32 Count=0;
    for(int32 Index=0;Index<Hand.Num();++Index){Count+=Index==0||Hand[Index].Group!=Hand[Index-1].Group?1:0;}
    return Count;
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
    return (IsOpen()&&OpenedAt>=0.&&Now-OpenedAt<OpenTime)||(BatchAt>=0.&&Now-BatchAt<DealTime+3*DealStagger);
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
void ULDWorkshop::AllocationApplied(const FLDBuildReceipt&){LDWidgets::PlayCue(this,ELDAudioCue::UIAddPoint);}

void ULDWorkshop::Present(const FInput& Input,const FGeometry*)
{
    const EMode Previous=Mode;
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
        // The page opens on the batches when one waits, else where it was left.
        if(View0.bValid&&(View0.bHasCardOffer||!View0.BankedOffers.IsEmpty())){Page=EPage::Cards;}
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
    Rebuild();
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
    L.Card=FBox2D(ForceInit);L.Left=FBox2D(ForceInit);L.Right=FBox2D(ForceInit);L.LibraryHead=FBox2D(ForceInit);
    L.Chip=FBox2D(ForceInit);L.RingInner=0.f;L.RingOuter=0.f;L.Rules.Reset();L.Groups.Reset();L.Outlet=FBox2D(ForceInit);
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
    // The field: the chip right of the band and, while the ring key is held, the stat ring at the centre.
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
        if(!IsOpen()&&Latest.bStatRing&&!Ring.Stats.IsEmpty())
        {
            // One wedge per stat around the screen's centre (the follow camera keeps the own character there); each wedge's
            // box is its bounds, and HitAt asks the wedge itself.
            L.RingCentre=L.Size*.5;L.RingInner=RingInner*U;L.RingOuter=RingOuter*U;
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
    if(!IsOpen()){return;}
    // The bottom the wings stop at: above the HUD band.
    const float Floor=(L.Band.bIsValid?float(L.Band.Min.Y):float(L.Size.Y)-150.f*U)-12.f*U;
    // The left wing: the table.
    const float LX=WingEdge*U,LW=WingWidth*U;
    {
        float Y=TableTop*U;
        L.Rows.Init(FBox2D(ForceInit),Ring.Hosts.Num());
        for(const int32 HostIndex:{1,2,3,0})
        {
            if(!Ring.Hosts.IsValidIndex(HostIndex)){continue;}
            const FHost& Host=Ring.Hosts[HostIndex];
            float H=BodyRow;
            if(HostIndex>=1&&HostIndex<=3)
            {
                if(Host.bLocked||Host.Active.IsNone()){H=LockedRow;}
                else
                {
                    int32 Tiles=0;for(const FCard& Card:Host.Cards){Tiles+=Card.Copies;}
                    if(RuleAfter(Host)!=INDEX_NONE){++Tiles;}
                    if(RowPreview.Host==HostIndex&&RowPreview.Slot&&RowPreview.Slot->Fit==LDHUD::ECraftFit::Fits){++Tiles;}
                    const int32 Lines=FMath::Max(1,FMath::DivideAndRoundUp(Tiles,5));
                    H=FMath::Max(SkillRow,48.f+Lines*CardPitch+4.f)+(PickerHost==HostIndex?StripHeight:0.f);
                }
            }
            else
            {
                int32 Tiles=0;for(const FCard& Card:Host.Cards){Tiles+=Card.Copies;}
                H=FMath::Max(BodyRow,12.f+FMath::Max(1,FMath::DivideAndRoundUp(Tiles,8))*CardPitch+4.f);
            }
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
    }
    // The right wing.
    const float RX=float(L.Size.X)-(WingEdge+WingWidth)*U,RW=WingWidth*U;
    {
        const FSlateFontInfo TabFont=Face(EFace::Figure,24.f,F);
        const float Tab0=36.f*F+22.f*F+WidthOf(FString::FromInt(Ring.Batches.Num()),TabFont);
        const float Tab1=36.f*F+22.f*F+20.f*F+8.f*F+WidthOf(FString::Printf(TEXT("◆%lld"),Ring.Unspent),TabFont);
        Add(EHit::Tab,INDEX_NONE,0,FBox2D(FVector2D(RX,TabTop*U),FVector2D(RX+Tab0,(TabTop+38.f)*U)));
        Add(EHit::Tab,INDEX_NONE,1,FBox2D(FVector2D(RX+Tab0+6.f*U,TabTop*U),FVector2D(RX+Tab0+6.f*U+Tab1,(TabTop+38.f)*U)));
        float Y=PageTop*U;
        const auto Buttons=[&](const FBox2D& Plate,int32 ShownIndex,bool bOpen)
        {
            const float BY=Plate.Min.Y+(bOpen?6.f:11.f)*U;
            const float RerollW=22.f*U+20.f*F+WidthOf(FString::FromInt(Ring.Rerolls),Face(EFace::Figure,19.f,F));
            const FBox2D Stash(FVector2D(Plate.Max.X-10.f*U-42.f*U,BY),FVector2D(Plate.Max.X-10.f*U,BY+30.f*U));
            const FBox2D Reroll(FVector2D(Stash.Min.X-6.f*U-RerollW,BY),FVector2D(Stash.Min.X-6.f*U,BY+30.f*U));
            Add(EHit::Stash,ShownIndex,INDEX_NONE,Stash);
            Add(EHit::Reroll,ShownIndex,INDEX_NONE,Reroll);
        };
        if(Page==EPage::Cards)
        {
            // The batches: the open ones as three cards, the folded ones as a line; each folds on its head.
            TArray<bool> Open;
            for(int32 Index=0;Index<Shown.Num();++Index){Open.Add(IsExpanded(Index));}
            const auto Needed=[&](bool bLibrary)
            {
                float H=0.f;
                for(const bool bOpen:Open){H+=(bOpen?OpenBatch:FoldedBatch)+BatchGap;}
                if(!Ring.Hand.IsEmpty()){H+=10.f+28.f+(bLibrary?Ring.Hand.Num()*LibraryPitch+HandGroups(Ring.Hand)*GroupHead+4.f+OutletRow:0.f);}
                return H*U;
            };
            // Zero scroll: what does not fit folds, the library first, then the open batches from the last.
            bLibraryFits=Y+Needed(true)<=Floor;
            for(int32 Index=Open.Num()-1;Index>0&&Y+Needed(false)>Floor;--Index){Open[Index]=false;}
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
            if(!Ring.Hand.IsEmpty())
            {
                Y+=10.f*U;
                L.LibraryHead=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+28.f*U));
                Add(EHit::Library,INDEX_NONE,INDEX_NONE,L.LibraryHead);
                Y+=34.f*U;
                if(bLibraryOpen&&bLibraryFits)
                {
                    for(int32 Index=0;Index<Ring.Hand.Num();++Index)
                    {
                        const ECardGroup Group=Ring.Hand[Index].Group;
                        if(Index==0||Ring.Hand[Index-1].Group!=Group)
                        {
                            FLayout::FGroupHead& Head=L.Groups.AddDefaulted_GetRef();
                            Head.Box=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+GroupHead*U));Head.Group=Group;
                            for(const FCard& Card:Ring.Hand){Head.Count+=Card.Group==Group?Card.Copies:0;}
                            Y+=GroupHead*U;
                        }
                        const FBox2D Row(FVector2D(RX,Y),FVector2D(RX+RW,Y+LibraryRow*U));
                        Add(EHit::Hand,INDEX_NONE,Index,Row);
                        Add(EHit::Mark,INDEX_NONE,Index,BoxAt(FVector2D(Row.Max.X-44.f*U,Row.GetCenter().Y-15.f*U),FVector2D(30.f,30.f)*U));
                        Y+=LibraryPitch*U;
                    }
                    // The outlet bar: sell the marked cards, or trade three of them.
                    Y+=4.f*U;
                    L.Outlet=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+OutletRow*U));
                    const float BW=150.f*U,BY=Y+7.f*U,BH=34.f*U;
                    Add(EHit::Trade,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-8.f*U-BW,BY),FVector2D(RX+RW-8.f*U,BY+BH)));
                    Add(EHit::Sell,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-16.f*U-2.f*BW,BY),FVector2D(RX+RW-16.f*U-BW,BY+BH)));
                    Y+=OutletRow*U;
                }
            }
        }
        else
        {
            // The stats: the unspent points and the respec, then the five rows.
            Add(EHit::Respec,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-44.f*U,Y),FVector2D(RX+RW,Y+30.f*U)));
            for(int32 Stat=0;Stat<Ring.Stats.Num();++Stat)
            {
                Add(EHit::Stat,INDEX_NONE,Stat,FBox2D(FVector2D(RX,Y+(40.f+Stat*StatPitch)*U),FVector2D(RX+RW,Y+(40.f+Stat*StatPitch+StatRow)*U)));
            }
            Y+=(40.f+Ring.Stats.Num()*StatPitch)*U;
            // The shop: the refresh, then the shelf and the build-card offer.
            if(Ring.bShop)
            {
                float SY=FMath::Max(Y+20.f*U,ShopTop*U);
                Add(EHit::ShopRefresh,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX,SY),FVector2D(RX+90.f*U,SY+30.f*U)));
                SY+=44.f*U;
                for(int32 Item=0;Item<Ring.Shop.Num();++Item)
                {
                    if(SY+ShopRow*U>Floor){break;}
                    Add(EHit::Shop,INDEX_NONE,Item,FBox2D(FVector2D(RX,SY),FVector2D(RX+RW,SY+ShopRow*U)));
                    SY+=ShopPitch*U;
                }
                Y=SY;
            }
        }
        L.Right=FBox2D(FVector2D(RX,TabTop*U),FVector2D(RX+RW,FMath::Max(Y,(TabTop+38.f)*U)));
    }
    LayoutCard();
}
void ULDWorkshop::LayoutCard()
{
    FLayout& L=Layout;
    L.Card=FBox2D(ForceInit);
    const FHit Shown0=Focus();
    if(Shown0.IsNone()||!IsOpen()){return;}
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
    const float Degrees=FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(float(Off.X),float(-Off.Y)))+360.f,360.f);
    const float Step=360.f/Ring.Stats.Num();
    return FMath::Min(int32(FMath::Fmod(Degrees+Step*.5f,360.f)/Step),Ring.Stats.Num()-1);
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
        if(L.Batches.Num()<Shown.Num()&&Page==EPage::Cards){Out.Add(FString::Printf(TEXT("%d batches do not fit"),Shown.Num()-L.Batches.Num()));}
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
    Flies.RemoveAll([Now=UiNow()](const FFly& Each){return Now-Each.At>FlyTime+FlashTime;});
    bTakesPointer=!Next.IsNone()||!Selected.IsNone();
    ApplyVisibility();
    // A library card looked at loses its 新 mark.
    const FHit Shown0=Focus();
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
void ULDWorkshop::ShowPage(EPage Next){Page=Next;}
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
        if(Event.GetWheelDelta()>0.f){StatBar->Allocate(Hit.Index);}else{StatBar->Refund(Hit.Index);}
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
    case EHit::Tab: Page=Hit.Index==1?EPage::Stats:EPage::Cards;LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);return;
    case EHit::Batch:
        if(const FBatch* Batch=BatchOf(Hit.Host)){Folded.Add(Batch->Offer,!IsExpanded(Hit.Host));LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);}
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
    case EHit::Library: bLibraryOpen=!bLibraryOpen;return;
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
        // The field's ring: a left click adds one point, a right click a burst; the page's rows take a point back on the right.
        if(!IsOpen()){StatBar->Allocate(Hit.Index,bRight?RingBurst:1);}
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
    if(bBody){P.Stroke(Shape,(bStrong?3.f:2.f)*U,bStrong?LDBroadcast::White:LDBroadcast::White.CopyWithNewOpacity(.55f),true);}
    else{Frame(P,Box,(bStrong?3.f:2.f)*U,bStrong?LDBroadcast::White:LDBroadcast::White.CopyWithNewOpacity(.55f));}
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
        P.Fill(RectOf(Row),LDBroadcast::Ink.CopyWithNewOpacity(.9f));
        if(bHot){Frame(P,Row,3.f*U,LDBroadcast::White);}
        else if(bTakes){Frame(P,Row,2.f*U,LDBroadcast::White.CopyWithNewOpacity(.45f));}
        else if(Shown0.Kind==EHit::Row&&Shown0.Host==HostIndex){Frame(P,Row,2.f*U,LDBroadcast::White.CopyWithNewOpacity(.45f));}
        // The key block.
        const FBox2D KeyBox(Row.Min,FVector2D(Row.Min.X+KeyWidth*U,Row.Max.Y));
        const bool bLocked=bSkill&&(Host.bLocked||Host.Active.IsNone());
        P.Fill(RectOf(KeyBox),bLocked?LDBroadcast::Raised:LDBroadcast::White);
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

void ULDWorkshop::PaintTabs(FPainter& P) const
{
    const float U=Layout.U,F=Layout.F;
    for(const FBoxHit& Each:Layout.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Tab){continue;}
        const bool bActive=(Each.Hit.Index==1)==(Page==EPage::Stats);
        const FLinearColor Ink=bActive?LDBroadcast::Ink:LDBroadcast::White;
        P.Fill(Lean(Each.Box,10.f*U,10.f*U),bActive?LDBroadcast::White:LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        if(Focus()==Each.Hit&&!bActive){Frame(P,Each.Box,2.f*U,LDBroadcast::White.CopyWithNewOpacity(.6f));}
        float X=float(Each.Box.Min.X)+18.f*F;
        const float IconTop=float(Each.Box.GetCenter().Y)-11.f*F;
        const FSlateFontInfo Figure=Face(EFace::Figure,24.f,F);
        if(Each.Hit.Index==0)
        {
            PaintIcon(P,EIcon::Stack,FVector2D(X,IconTop),22.f*F,Ink);X+=28.f*F;
            P.Text(FString::FromInt(Ring.Batches.Num()),FVector2D(X,Each.Box.GetCenter().Y),Figure,Ring.Batches.IsEmpty()?LDBroadcast::Mute:LDBroadcast::Orange,FVector2D(0.,.5));
        }
        else
        {
            PaintIcon(P,EIcon::Radar,FVector2D(X,IconTop),22.f*F,Ink);X+=26.f*F;
            PaintIcon(P,EIcon::Bag,FVector2D(X,IconTop),22.f*F,Ink);X+=26.f*F;
            P.Text(FString::Printf(TEXT("◆%lld"),Ring.Unspent),FVector2D(X,Each.Box.GetCenter().Y),Figure,Ring.Unspent>0?LDBroadcast::Orange:LDBroadcast::Mute,FVector2D(0.,.5));
        }
    }
}

void ULDWorkshop::PaintBatches(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const double Now=UiNow();
    const auto Button=[&](const FBox2D& Box,bool bHot,bool bOff)
    {
        P.Fill(Lean(Box,10.f*U,10.f*U),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        P.Stroke(Lean(Box,10.f*U,10.f*U),1.f*U,LDBroadcast::White.CopyWithNewOpacity(bHot?.9f:.35f),true);
        return bOff?LDBroadcast::Mute:LDBroadcast::White;
    };
    for(int32 Index=0;Index<L.Batches.Num();++Index)
    {
        const FBatch* Batch=BatchOf(Index);
        if(!Batch){continue;}
        const FBox2D Plate=L.Batches[Index];
        const bool bOpen=float(Plate.GetSize().Y)>FoldedBatch*U+1.f;
        const float Age=BatchAt<0.?1.f:FMath::Clamp(float((Now-BatchAt-Index*DealStagger)/DealTime),0.f,1.f);
        const float Saved=P.Opacity;P.Opacity*=1.f-FMath::Square(1.f-Age);
        P.Fill(RectOf(Plate),LDBroadcast::Ink.CopyWithNewOpacity(.9f));
        // The first shown batch (the one 1/2/3 take) carries the orange edge.
        const bool bFirst=Index==0&&!Stashed.Contains(Batch->Offer);
        if(bFirst){P.Fill(RectOf(FBox2D(Plate.Min,FVector2D(Plate.Min.X+4.f*U,Plate.Max.Y))),LDBroadcast::Orange);}
        // The head: the fold mark, the source and the kind.
        {
            const float Y=Plate.Min.Y+(bOpen?22.f:26.f)*U;
            float X=Plate.Min.X+12.f*U;
            PaintFold(P,FVector2D(X+5.f*U,Y),10.f*U,bOpen,LDBroadcast::Grey);X+=18.f*U;
            X+=float(P.Text(Batch->Source,FVector2D(X,Y),Face(EFace::Figure,22.f,F),LDBroadcast::White,FVector2D(0.,.5)).X)+6.f*U;
            P.Text(Batch->Kind,FVector2D(X,Y+1.f*U),Face(EFace::Bold,16.f,F),LDBroadcast::Grey,FVector2D(0.,.5));
        }
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Host!=Index){continue;}
            if(Each.Hit.Kind==EHit::Reroll)
            {
                const FLinearColor Ink=Button(Each.Box,Shown0==Each.Hit,Ring.Rerolls<=0);
                PaintIcon(P,EIcon::Reroll,FVector2D(Each.Box.Min.X+11.f*U,Each.Box.GetCenter().Y-10.f*U),20.f*U,Ink);
                P.Text(FString::FromInt(Ring.Rerolls),FVector2D(Each.Box.Min.X+36.f*U,Each.Box.GetCenter().Y),Face(EFace::Figure,19.f,F),Ink,FVector2D(0.,.5));
            }
            else if(Each.Hit.Kind==EHit::Stash)
            {
                const FLinearColor Ink=Button(Each.Box,Shown0==Each.Hit,false);
                PaintIcon(P,EIcon::Stash,Each.Box.GetCenter()-FVector2D(10.f,10.f)*U,20.f*U,Ink);
            }
            else if(Each.Hit.Kind==EHit::Option&&Batch->Options.IsValidIndex(Each.Hit.Index))
            {
                const FOption& Option=Batch->Options[Each.Hit.Index];
                const bool bHot=Shown0==Each.Hit||(bDragging&&DraggedOption==Each.Hit);
                if(bOpen)
                {
                    // An open batch: the number key (the first batch only), the tile with its target, the name and the effect.
                    P.Fill(RectOf(Each.Box),LDBroadcast::White.CopyWithNewOpacity(bHot?.12f:.04f));
                    if(bHot){Frame(P,Each.Box,3.f*U,LDBroadcast::White);}
                    if(bFirst){P.Text(FString::FromInt(Each.Hit.Index+1),Each.Box.Min+FVector2D(8.f,4.f)*U,Face(EFace::Figure,20.f,F),LDBroadcast::Grey);}
                    const FBox2D Tile=BoxAt(Each.Box.Min+FVector2D(58.f,14.f)*U,FVector2D(72.f,72.f)*U);
                    PaintTile(P,Tile,Option.IconId,Option.Name,Option.Form,Option.Id,ETile::Plain,Option.Target,true);
                    const float CX=float(Each.Box.GetCenter().X);
                    P.Text(OneLine(Option.Name,Face(EFace::Heavy,20.f,F),180.f*U),FVector2D(CX,Each.Box.Min.Y+96.f*U),Face(EFace::Heavy,20.f,F),LDBroadcast::White,FVector2D(.5,0.));
                    float Y=Each.Box.Min.Y+126.f*U;
                    for(const FString& Line:LDRingPaint::Wrap(Option.Text,Face(EFace::Regular,15.f,F),168.f*U,2))
                    {
                        P.Text(Line,FVector2D(CX,Y),Face(EFace::Regular,15.f,F),LDBroadcast::Grey,FVector2D(.5,0.));Y+=20.f*F;
                    }
                }
                else
                {
                    // A folded batch: a small tile and the name.
                    if(bHot){P.Fill(RectOf(Each.Box),LDBroadcast::White.CopyWithNewOpacity(.12f));}
                    PaintTile(P,BoxAt(Each.Box.Min,FVector2D(40.f,40.f)*U),Option.IconId,Option.Name,Option.Form,Option.Id,bHot?ETile::Hot:ETile::Plain);
                    P.Text(OneLine(Option.Name,Face(EFace::Bold,15.f,F),54.f*U),FVector2D(Each.Box.Min.X+46.f*U,Each.Box.GetCenter().Y),Face(EFace::Bold,15.f,F),LDBroadcast::White,FVector2D(0.,.5));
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
    if(L.Outlet.bIsValid){P.Fill(RectOf(L.Outlet),LDBroadcast::Ink.CopyWithNewOpacity(.9f));}
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const bool bOpen=bLibraryOpen&&bLibraryFits;
    float X=float(L.LibraryHead.Min.X);
    const float Y=float(L.LibraryHead.GetCenter().Y);
    if(!bOpen){PaintFold(P,FVector2D(X+5.f*U,Y),10.f*U,false,LDBroadcast::Grey);X+=18.f*U;}
    PaintIcon(P,EIcon::Tray,FVector2D(X,Y-10.f*F),20.f*F,LDBroadcast::White);
    P.Text(FString::FromInt(Ring.Hand.Num()),FVector2D(X+32.f*F,Y),Face(EFace::Figure,22.f,F),LDBroadcast::White,FVector2D(0.,.5));
    if(!bOpen){return;}
    for(const FLayout::FGroupHead& Head:L.Groups)
    {
        P.Text(FString::Printf(TEXT("%s · %d"),*GroupTitle(Head.Group),Head.Count),FVector2D(Head.Box.Min.X+4.f*U,Head.Box.GetCenter().Y),
            Face(EFace::Bold,15.f,F),LDBroadcast::Grey,FVector2D(0.,.5));
    }
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Mark&&Ring.Hand.IsValidIndex(Each.Hit.Index))
        {
            const FCard& Card=Ring.Hand[Each.Hit.Index];
            int32 Count=0;for(const FName Key:Card.Keys){Count+=Marked.Contains(Key)?1:0;}
            // A row of copies shows how many are marked; a single card shows a check.
            if(Count>0)
            {
                P.Fill(RectOf(Each.Box),LDBroadcast::Orange);
                if(Card.Keys.Num()>1){P.Text(FString::FromInt(Count),Each.Box.GetCenter(),Face(EFace::Figure,20.f,F),LDBroadcast::Ink,FVector2D(.5,.5));}
                else{PaintCheck(P,Each.Box.Min+FVector2D(5.f,5.f)*U,20.f*U,true,LDBroadcast::Ink);}
            }
            else{P.Stroke(RectOf(Each.Box),2.f*U,LDBroadcast::White.CopyWithNewOpacity(Shown0==Each.Hit?.9f:.4f),true);}
            continue;
        }
        if(Each.Hit.Kind==EHit::Sell||Each.Hit.Kind==EHit::Trade)
        {
            const bool bSell=Each.Hit.Kind==EHit::Sell;
            const bool bReady=bSell?!Marked.IsEmpty():Marked.Num()==LDProgression::CardTradeCount;
            const FLinearColor Ink=bSell?LDBroadcast::Gold:LDBroadcast::White;
            const FString Label=bSell?FString::Printf(TEXT("卖出 +%lld 点"),LDProgression::CardSellPoints*Marked.Num())
                :FString::Printf(TEXT("三换一 %d/%d"),Marked.Num(),LDProgression::CardTradeCount);
            if(bReady){P.Fill(RectOf(Each.Box),Ink.CopyWithNewOpacity(.18f));}
            P.Stroke(RectOf(Each.Box),(Shown0==Each.Hit?2.f:1.f)*U,Ink.CopyWithNewOpacity(bReady?1.f:.35f),true);
            P.Text(Label,Each.Box.GetCenter(),Face(EFace::Bold,17.f,F),bReady?Ink:LDBroadcast::Mute,FVector2D(.5,.5));
            continue;
        }
        if(Each.Hit.Kind!=EHit::Hand||!Ring.Hand.IsValidIndex(Each.Hit.Index)){continue;}
        const FCard& Card=Ring.Hand[Each.Hit.Index];
        const bool bHeld=Card.Key==Selected;
        const bool bHot=Shown0==Each.Hit;
        const float Saved=P.Opacity;
        if(bDragging&&bHeld){P.Opacity*=.45f;}
        P.Fill(RectOf(Each.Box),LDBroadcast::Ink.CopyWithNewOpacity(.9f));
        if(bHot||bHeld){Frame(P,Each.Box,(bHeld?3.f:2.f)*U,LDBroadcast::White.CopyWithNewOpacity(bHeld?1.f:.6f));}
        PaintTile(P,BoxAt(Each.Box.Min+FVector2D(8.f,4.f)*U,FVector2D(54.f,54.f)*U),Card.IconId,Card.Name,Card.Form,Card.Definition,
            bDragging&&bHeld?ETile::Dim:ETile::Plain,Card.Target);
        const float TX=Each.Box.Min.X+78.f*U,TW=float(Each.Box.Max.X)-TX-56.f*U;
        FString Name=Card.Name;
        if(Card.Copies>1){Name+=FString::Printf(TEXT(" ×%d"),Card.Copies);}
        const float NameW=float(P.Text(OneLine(Name,Face(EFace::Bold,19.f,F),TW),FVector2D(TX,Each.Box.Min.Y+6.f*U),Face(EFace::Bold,19.f,F),LDBroadcast::White).X);
        if(Card.bFresh)
        {
            const FSlateFontInfo Font=Face(EFace::Heavy,14.f,F);
            const FBox2D Chip(FVector2D(TX+NameW+8.f*U,Each.Box.Min.Y+8.f*U),FVector2D(TX+NameW+8.f*U+WidthOf(TEXT("新"),Font)+12.f*U,Each.Box.Min.Y+28.f*U));
            P.Fill(RectOf(Chip),LDBroadcast::Orange);P.Text(TEXT("新"),Chip.GetCenter(),Font,LDBroadcast::Ink,FVector2D(.5,.5));
        }
        P.Text(OneLine(Card.Text,Face(EFace::Regular,15.f,F),TW),FVector2D(TX,Each.Box.Min.Y+33.f*U),Face(EFace::Regular,15.f,F),LDBroadcast::Grey);
        P.Opacity=Saved;
    }
}

void ULDWorkshop::PaintStatRow(FPainter& P,const FBox2D& Row,int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)){return;}
    const float U=Layout.U,F=Layout.F;
    const FStat& Each=Ring.Stats[Stat];
    const bool bHot=Focus()==FHit{EHit::Stat,INDEX_NONE,Stat};
    P.Fill(RectOf(Row),LDBroadcast::Ink.CopyWithNewOpacity(.9f));
    if(bHot){Frame(P,Row,2.f*U,LDBroadcast::White.CopyWithNewOpacity(.6f));}
    const float Y=float(Row.GetCenter().Y);
    float X=Row.Min.X+14.f*U;
    P.Text(Each.Name,FVector2D(X,Y),Face(EFace::Bold,20.f,F),LDBroadcast::White,FVector2D(0.,.5));
    X+=60.f*F;
    P.Text(FString::FromInt(Each.Points),FVector2D(X+36.f*F,Y),Face(EFace::Figure,30.f,F),Each.bKeystone?LDBroadcast::Orange:LDBroadcast::White,FVector2D(1.,.5));
    X+=50.f*F;
    const float PlusW=30.f*U;
    const float LineW=float(Row.Max.X)-X-PlusW-22.f*U;
    P.Text(OneLine(StatLine(Ring.Derived,Stat),Face(EFace::Regular,16.f,F),LineW),FVector2D(X,Y),Face(EFace::Regular,16.f,F),LDBroadcast::Grey,FVector2D(0.,.5));
    // The orange plus while points wait.
    const FBox2D Plus(FVector2D(Row.Max.X-14.f*U-PlusW,Y-15.f*U),FVector2D(Row.Max.X-14.f*U,Y+15.f*U));
    P.Fill(RectOf(Plus),Ring.Unspent>0?LDBroadcast::Orange:LDBroadcast::Raised);
    P.Text(TEXT("+"),Plus.GetCenter(),Face(EFace::Heavy,26.f,F),Ring.Unspent>0?LDBroadcast::Ink:LDBroadcast::Mute,FVector2D(.5,.5));
}

void ULDWorkshop::PaintStats(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const float X=float(L.Right.Min.X);
    P.Text(FString::Printf(TEXT("◆%lld"),Ring.Unspent),FVector2D(X,(PageTop+15.f)*U),Face(EFace::Figure,28.f,F),Ring.Unspent>0?LDBroadcast::Orange:LDBroadcast::Mute,FVector2D(0.,.5));
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Stat){PaintStatRow(P,Each.Box,Each.Hit.Index);}
        else if(Each.Hit.Kind==EHit::Respec)
        {
            // The respec is a rest service: shown dim outside a rest.
            const bool bOff=!Ring.bShopOpen&&Latest.RestIndex==INDEX_NONE;
            P.Fill(Lean(Each.Box,10.f*U,10.f*U),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
            P.Stroke(Lean(Each.Box,10.f*U,10.f*U),1.f*U,LDBroadcast::White.CopyWithNewOpacity(Focus()==Each.Hit?.9f:.35f),true);
            PaintIcon(P,EIcon::Reset,Each.Box.GetCenter()-FVector2D(11.f,11.f)*U,22.f*U,bOff?LDBroadcast::Mute:LDBroadcast::White);
        }
    }
}

void ULDWorkshop::PaintShop(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!Ring.bShop){return;}
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    // The death wait shows the shelf greyed: the shop opens in a rest.
    const float Saved=P.Opacity;
    if(!Ring.bShopOpen){P.Opacity*=.4f;}
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::ShopRefresh)
        {
            P.Fill(Lean(Each.Box,10.f*U,10.f*U),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
            PaintIcon(P,EIcon::Reroll,FVector2D(Each.Box.Min.X+12.f*U,Each.Box.GetCenter().Y-10.f*U),20.f*U,LDBroadcast::White);
            P.Text(FString::Printf(TEXT("◆%d"),Ring.RefreshPrice),FVector2D(Each.Box.Min.X+38.f*U,Each.Box.GetCenter().Y),Face(EFace::Figure,20.f,F),LDBroadcast::White,FVector2D(0.,.5));
            continue;
        }
        if(Each.Hit.Kind!=EHit::Shop||!Ring.Shop.IsValidIndex(Each.Hit.Index)){continue;}
        const FShopItem& Item=Ring.Shop[Each.Hit.Index];
        const bool bHot=Shown0==Each.Hit;
        const float ItemSaved=P.Opacity;
        if(Item.bSold){P.Opacity*=.35f;}
        P.Fill(Lean(Each.Box,10.f*U,10.f*U),LDBroadcast::Ink.CopyWithNewOpacity(.9f));
        if(bHot){P.Stroke(Lean(Each.Box,10.f*U,10.f*U),2.f*U,LDBroadcast::White,true);}
        const FBox2D Tile=BoxAt(Each.Box.Min+FVector2D(18.f,3.f)*U,FVector2D(52.f,52.f)*U);
        if(Item.Slot==FLDBuildCommand::ShopSkillPointSlot)
        {
            Frame(P,Tile,2.f*U,LDBroadcast::White.CopyWithNewOpacity(.55f));
            P.Text(TEXT("三选"),Tile.GetCenter()-FVector2D(0.,10.f*U),Face(EFace::Heavy,17.f,F),LDBroadcast::White,FVector2D(.5,.5));
            P.Text(TEXT("一"),Tile.GetCenter()+FVector2D(0.,11.f*U),Face(EFace::Heavy,17.f,F),LDBroadcast::White,FVector2D(.5,.5));
        }
        else{PaintTile(P,Tile,Item.IconId,Item.Name,LDHUD::CardFace(Item.Id,Latest.Content,Latest.Stats).Form,Item.Id,ETile::Plain);}
        const float TX=Each.Box.Min.X+84.f*U;
        const FString Price=Item.bSold?FString(TEXT("已买")):Diamonds(Item.Price);
        const float PriceW=WidthOf(Price,Face(EFace::Bold,20.f,F));
        const float TW=float(Each.Box.Max.X)-TX-PriceW-36.f*U;
        P.Text(OneLine(Item.Name,Face(EFace::Bold,20.f,F),TW),FVector2D(TX,Each.Box.Min.Y+6.f*U),Face(EFace::Bold,20.f,F),LDBroadcast::White);
        P.Text(OneLine(Item.Note,Face(EFace::Regular,16.f,F),TW),FVector2D(TX,Each.Box.Min.Y+32.f*U),Face(EFace::Regular,16.f,F),LDBroadcast::Grey);
        P.Text(Price,FVector2D(Each.Box.Max.X-18.f*U,Each.Box.GetCenter().Y),Face(EFace::Bold,20.f,F),LDBroadcast::White,FVector2D(1.,.5));
        P.Opacity=ItemSaved;
    }
    P.Opacity=Saved;
    if(!Ring.bShopOpen)
    {
        // Why it is grey: 休息开放, beside the refresh.
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Kind!=EHit::ShopRefresh){continue;}
            P.Text(TEXT("休息开放"),FVector2D(Each.Box.Max.X+14.f*U,Each.Box.GetCenter().Y),Face(EFace::Bold,18.f,F),LDBroadcast::Grey,FVector2D(0.,.5));
        }
    }
}

void ULDWorkshop::PaintCard(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!L.Card.bIsValid){return;}
    const FInfo Info=InfoOf(Focus());
    if(Info.Name.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FBox2D Card=L.Card;
    P.Fill(RectOf(Card),LDBroadcast::Ink.CopyWithNewOpacity(.95f));
    P.Fill(RectOf(FBox2D(Card.Min,FVector2D(Card.Max.X,Card.Min.Y+4.f*U))),LDBroadcast::White);
    const float X=Card.Min.X+16.f*U,TextW=float(Card.GetSize().X)-50.f*U;
    float Y=Card.Min.Y+14.f*U;
    {
        const float NameW=float(P.Text(OneLine(Info.Name,Face(EFace::Heavy,24.f,F),TextW),FVector2D(X,Y),Face(EFace::Heavy,24.f,F),LDBroadcast::White).X);
        if(!Info.Kind.IsEmpty()){P.Text(Info.Kind,FVector2D(X+NameW+10.f*U,Y+6.f*F),Face(EFace::Bold,18.f,F),LDBroadcast::Grey);}
        Y+=36.f*F;
    }
    const FSlateFontInfo Body=Face(EFace::Regular,18.f,F);
    for(const FString& Gain:Info.Gains)
    {
        bool bFirst=true;
        for(const FString& Line:LDRingPaint::Wrap(Gain,Body,TextW,3))
        {
            if(bFirst){P.Text(TEXT("+"),FVector2D(X,Y),Face(EFace::Heavy,18.f,F),LDBroadcast::White);}
            P.Text(Line,FVector2D(X+18.f*U,Y),Body,LDBroadcast::White);Y+=25.f*F;bFirst=false;
        }
    }
    for(const FString& Cost:Info.Costs)
    {
        bool bFirst=true;
        for(const FString& Line:LDRingPaint::Wrap(Cost,Body,TextW,2))
        {
            if(bFirst){P.Fill(RectOf(FBox2D(FVector2D(X+1.f*U,Y+12.f*F),FVector2D(X+12.f*U,Y+15.f*F))),LDBroadcast::LiveRed);}
            P.Text(Line,FVector2D(X+18.f*U,Y),Body,LDBroadcast::Grey);Y+=25.f*F;bFirst=false;
        }
    }
    for(const FString& Line:LDRingPaint::Wrap(Info.Body,Body,TextW+18.f*U,5)){P.Text(Line,FVector2D(X,Y),Body,LDBroadcast::White.CopyWithNewOpacity(.9f));Y+=25.f*F;}
    if(!Info.Target.IsEmpty())
    {
        Y+=10.f*U;
        const float ArrowW=float(P.Text(TEXT("→ "),FVector2D(X,Y),Body,LDBroadcast::White).X);
        const FSlateFontInfo Key=Info.Target==TEXT("体")?Face(EFace::Heavy,16.f,F):Face(EFace::Figure,18.f,F);
        const FBox2D Chip(FVector2D(X+ArrowW,Y+2.f*F),FVector2D(X+ArrowW+WidthOf(Info.Target,Key)+12.f*U,Y+22.f*F));
        P.Fill(RectOf(Chip),LDBroadcast::White);P.Text(Info.Target,Chip.GetCenter(),Key,LDBroadcast::Ink,FVector2D(.5,.5));
        Y+=26.f*F;
    }
    if(!Info.Delta.IsEmpty())
    {
        // 劲 35 → 43: the new number orange.
        FString From,To;
        if(Info.Delta.Split(TEXT("→"),&From,&To))
        {
            const float FromW=float(P.Text(From.TrimEnd()+TEXT("→"),FVector2D(X,Y),Body,LDBroadcast::White).X);
            P.Text(To.TrimStart(),FVector2D(X+FromW,Y),Face(EFace::Bold,18.f,F),LDBroadcast::Orange);
        }
        else{P.Text(Info.Delta,FVector2D(X,Y),Body,LDBroadcast::White);}
        Y+=25.f*F;
    }
    if(!Info.Extra.IsEmpty()){P.Text(OneLine(Info.Extra,Body,TextW),FVector2D(X,Y),Body,LDBroadcast::Orange);}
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
    if(L.RingOuter<=0.f||Ring.Stats.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FVector2D C=L.RingCentre;
    const float R=L.RingOuter,R0=L.RingInner;
    const int32 Count=Ring.Stats.Num();
    const float Step=360.f/Count;
    const FHit Shown0=Focus();
    // The wedges over a light disc (the fight stays visible through it).
    P.Fill(LDRingPaint::Arc(C,R+8.f*U,0.f,357.f,60),LDBroadcast::Ink.CopyWithNewOpacity(.35f));
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const float A0=Stat*Step-Step*.5f+1.f,A1=Stat*Step+Step*.5f-1.f;
        const bool bHot=Shown0==FHit{EHit::Stat,INDEX_NONE,Stat};
        const FLinearColor Ink=bHot?LDBroadcast::Orange.CopyWithNewOpacity(.3f):LDBroadcast::White.CopyWithNewOpacity(.07f);
        P.Band(LDRingPaint::Arc(C,R0,A0,A1,16),LDRingPaint::Arc(C,R,A0,A1,16),[&Ink](FVector2D){return Ink;});
    }
    // The web (the full and the half mark) and the radar of the points, full at the keystone.
    int32 Most=FMath::Max(Ring.Keystone,1);
    for(const FStat& Each:Ring.Stats){Most=FMath::Max(Most,Each.Points);}
    TArray<FVector2D> Outer,Middle,Radar;
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        Outer.Add(LDRingPaint::Polar(C,R,Stat*Step));
        Middle.Add(LDRingPaint::Polar(C,(R0+R)*.5f,Stat*Step));
        Radar.Add(LDRingPaint::Polar(C,R0+(R-R0)*FMath::Clamp(float(Ring.Stats[Stat].Points)/Most,0.f,1.f),Stat*Step));
    }
    P.Stroke(Outer,1.f*U,LDBroadcast::White.CopyWithNewOpacity(.2f),true);
    P.Stroke(Middle,1.f*U,LDBroadcast::White.CopyWithNewOpacity(.12f),true);
    for(int32 Stat=0;Stat<Count;++Stat){P.Fill({C,Radar[Stat],Radar[(Stat+1)%Count]},LDBroadcast::Gold.CopyWithNewOpacity(.22f));}
    P.Stroke(Radar,2.f*U,LDBroadcast::Gold,true);
    // The centre: the unspent points and the two clicks.
    P.Fill(LDRingPaint::Arc(C,R0-8.f*U,0.f,357.f,40),LDBroadcast::Ink.CopyWithNewOpacity(.85f));
    P.Stroke(LDRingPaint::Arc(C,R0-8.f*U,0.f,357.f,40),2.f*U,LDBroadcast::Orange.CopyWithNewOpacity(.55f),true);
    P.Text(FString::Printf(TEXT("◆%lld"),Ring.Unspent),C-FVector2D(0.,18.f*U),Face(EFace::Figure,34.f,F),Ring.Unspent>0?LDBroadcast::Orange:LDBroadcast::Mute,FVector2D(.5,.5));
    P.Text(FString::Printf(TEXT("左键 +1 · 右键 +%d"),RingBurst),C+FVector2D(0.,22.f*U),Face(EFace::Regular,14.f,F),LDBroadcast::Grey,FVector2D(.5,.5));
    // Each stat's name, its points and what they raise, outside its wedge.
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const FStat& Each=Ring.Stats[Stat];
        const FVector2D At=LDRingPaint::Polar(C,R+40.f*U,Stat*Step);
        const bool bHot=Shown0==FHit{EHit::Stat,INDEX_NONE,Stat};
        P.Text(Each.Name,At-FVector2D(0.,12.f*U),Face(EFace::Heavy,22.f,F),bHot?LDBroadcast::Orange:LDBroadcast::White,FVector2D(.5,.5));
        const FString Line=FString::Printf(TEXT("%d 点 · %s"),Each.Points,*StatLine(Ring.Derived,Stat));
        P.Text(OneLine(Line,Face(EFace::Regular,15.f,F),260.f*U),At+FVector2D(0.,14.f*U),Face(EFace::Regular,15.f,F),
            Each.bKeystone?LDBroadcast::Orange:LDBroadcast::Grey,FVector2D(.5,.5));
    }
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
    // Side scrims (72% at the edge, 50% at 600 design px, clear by 720) and the bottom scrim (66% at the edge, clear by 320),
    // combined as layers of ink; never over a HUD surface (this layer is under them).
    FPainter P(Elements,Geometry,Layer);
    P.Opacity=Open;
    const float U=Layout.U;
    const FVector2D Size=Geometry.GetLocalSize();
    const auto Side=[](float X){return X<600.f?FMath::Lerp(.72f,.5f,X/600.f):X<720.f?FMath::Lerp(.5f,0.f,(X-600.f)/120.f):0.f;};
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
            const float Low=FMath::Clamp(.66f*(1.f-float(Size.Y-At.Y)/(320.f*U)),0.f,.66f);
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
        PaintTabs(P);
        if(Page==EPage::Cards){PaintBatches(P);PaintLibrary(P);}
        else{PaintStats(P);PaintShop(P);}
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
