#include "UI/LDPopup.h"
#include "UI/LDTween.h"
#include "LDAstraStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDWidgets.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RichTextBlock.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/DataTable.h"

namespace LDPopup
{
namespace
{
    using FPainter=TFunction<void(const LDUIPaint::FContext&)>;

    FBox2D Whole(const LDUIPaint::FContext& P){return FBox2D(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));}

    UWidget* PaintOnly(UWidgetTree* Tree,FPainter Painter)
    {
        auto* Layer=Tree->ConstructWidget<ULDPaintLayer>();Layer->Painter=MoveTemp(Painter);
        return Layer;
    }

    // Child inset over a painted surface that fills the overlay.
    UOverlay* Painted(UWidgetTree* Tree,UWidget* Child,const FMargin& Inset,FPainter Painter)
    {
        auto* Surface=Tree->ConstructWidget<UOverlay>();
        UOverlaySlot* LayerSlot=Surface->AddChildToOverlay(PaintOnly(Tree,MoveTemp(Painter)));
        LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);
        UOverlaySlot* ChildSlot=Surface->AddChildToOverlay(Child);
        ChildSlot->SetHorizontalAlignment(HAlign_Fill);ChildSlot->SetVerticalAlignment(VAlign_Fill);ChildSlot->SetPadding(Inset);
        return Surface;
    }

    // A command button with no face of its own: the painted content is the whole surface.
    ULDCommandButton* Bare(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,UTextBlock*& Label)
    {
        ULDCommandButton* Button=LDWidgets::Button(Tree,Caption,MoveTemp(Action),false,Name);
        LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
        FButtonStyle Style=Button->GetStyle();
        Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
        Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
        Label=CastChecked<UTextBlock>(Button->GetContent());
        Label->RemoveFromParent();
        Label->SetAutoWrapText(false);Label->SetJustification(ETextJustify::Center);
        return Button;
    }

    struct FLook{bool bHot=false;bool bDown=false;bool bFocus=false;bool bOff=false;};
    FLook LookOf(const TWeakObjectPtr<ULDCommandButton>& Weak)
    {
        FLook Look;
        if(!Weak.IsValid()){return Look;}
        Look.bOff=!Weak->GetIsEnabled();
        Look.bHot=!Look.bOff&&Weak->IsHovered();
        // Keyboard or gamepad focus only: a click also focuses the button but needs no rim.
        const TSharedPtr<SWidget> Slate=Weak->GetCachedWidget();
        const TOptional<EFocusCause> Cause=Slate.IsValid()?Slate->HasAnyUserFocus():TOptional<EFocusCause>();
        Look.bFocus=Cause.IsSet()&&Cause.GetValue()!=EFocusCause::Mouse;
        Look.bDown=!Look.bOff&&Weak->IsPressed();
        return Look;
    }

    void StrokeSlab(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Color,float Width)
    {
        TArray<FVector2D> Points=LDBroadcastPaint::Slab(Box);
        if(Points.Num()>0){const FVector2D First=Points[0];Points.Add(First);}
        P.Stroke(Layer,Points,Color,Width);
    }

    // The painted face fills the whole button (a UButton centres its content by default).
    void FillContent(ULDCommandButton* Button)
    {
        if(auto* Slot=Cast<UButtonSlot>(Button->GetContent()?Button->GetContent()->Slot:nullptr)){Slot->SetHorizontalAlignment(HAlign_Fill);Slot->SetVerticalAlignment(VAlign_Fill);Slot->SetPadding(FMargin(0));}
    }

    bool IsDigit(TCHAR C){return C>=TEXT('0')&&C<=TEXT('9');}
}
}

FSlateFontInfo LDPopup::TitleFont(float Px,float Scale){return LDUIFonts::Font(LDUIFonts::ERole::Title,FMath::Max(1.f,FMath::RoundToFloat(LDBroadcastPaint::PointsOf(Px)*Scale)));}
FSlateFontInfo LDPopup::BodyFont(float Px,float Scale,bool bBold)
{return LDUIFonts::Font(bBold?LDUIFonts::ERole::Strong:LDUIFonts::ERole::Body,FMath::Max(1.f,FMath::RoundToFloat(LDBroadcastPaint::PointsOf(Px)*Scale)));}
FSlateFontInfo LDPopup::NumFont(float Px,float Scale){return LDUIFonts::Font(LDUIFonts::ERole::Figure,FMath::Max(1.f,FMath::RoundToFloat(LDBroadcastPaint::PointsOf(Px)*Scale)));}

UTextBlock* LDPopup::Line(UWidgetTree* Tree,const FString& Value,float Px,const FLinearColor& Color,float Scale,LDUIFonts::ERole Role,bool bWrap)
{
    UTextBlock* Label=LDWidgets::Text(Tree,Value,1,NAME_None,Role);
    Label->SetFont(LDUIFonts::Font(Role,FMath::Max(1.f,FMath::RoundToFloat(LDBroadcastPaint::PointsOf(Px)*Scale))));
    Label->SetColorAndOpacity(FSlateColor(Color));
    Label->SetAutoWrapText(bWrap);
    return Label;
}

UWidget* LDPopup::Key(UWidgetTree* Tree,const FString& Caption,float Scale)
{
    UTextBlock* Label=Line(Tree,Caption,16.f,Soft,Scale,LDUIFonts::ERole::Strong);
    Label->SetJustification(ETextJustify::Center);
    auto* Min=Tree->ConstructWidget<USizeBox>();Min->SetMinDesiredWidth(34.f);
    Min->SetContent(Painted(Tree,Label,FMargin(9.f,3.f),[](const LDUIPaint::FContext& P)
    {P.Frame(P.Layer,LDUIPaint::EShape::Rounded,Whole(P),Faint,1.5f,4.f);}));
    Min->SetVisibility(ESlateVisibility::HitTestInvisible);
    return Min;
}

ULDCommandButton* LDPopup::KeyButton(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,float Scale)
{
    UTextBlock* Label=nullptr;
    ULDCommandButton* Button=Bare(Tree,Caption,MoveTemp(Action),Name,Label);
    Label->SetFont(BodyFont(16.f,Scale,true));Label->SetColorAndOpacity(FSlateColor(Soft));
    TWeakObjectPtr<ULDCommandButton> Weak(Button);
    auto* Min=Tree->ConstructWidget<USizeBox>();Min->SetMinDesiredWidth(34.f);
    Min->SetContent(Painted(Tree,Label,FMargin(9.f,3.f),[Weak](const LDUIPaint::FContext& P)
    {
        const FLook Look=LookOf(Weak);
        if(Look.bHot||Look.bDown){P.Fill(P.Layer,Whole(P),FLinearColor(1,1,1,.08f),4.f);}
        P.Frame(P.Layer+1,LDUIPaint::EShape::Rounded,Whole(P),Look.bHot||Look.bFocus?Soft:Faint,1.5f,4.f);
    }));
    Button->SetContent(Min);
    return Button;
}

ULDCommandButton* LDPopup::Slab(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,float Scale,ESlab Kind,float Px,FMargin Pad)
{
    UTextBlock* Label=nullptr;
    ULDCommandButton* Button=Bare(Tree,Caption,MoveTemp(Action),Name,Label);
    const bool bDanger=Kind==ESlab::Danger;
    Label->SetFont(TitleFont(Px,Scale));Label->SetColorAndOpacity(FSlateColor(bDanger?FLinearColor::White:SlabInk));
    TWeakObjectPtr<ULDCommandButton> Weak(Button);
    Button->SetContent(Painted(Tree,Label,Pad,[Weak,bDanger](const LDUIPaint::FContext& P)
    {
        const FLook Look=LookOf(Weak);
        const FBox2D Box=Whole(P).ShiftBy(Look.bDown?FVector2D(2.,2.):FVector2D::ZeroVector);
        // Keyboard focus is the white rim around the slab; hover lightens it; a disabled slab is grey.
        if(Look.bFocus){LDBroadcastPaint::FillSlab(P,P.Layer,LDUIPaint::Grow(Box,3.f),FLinearColor::White);}
        const FLinearColor Ink=Look.bOff?Faint:bDanger?(Look.bHot?FLinearColor(FColor(0xF0,0x4A,0x55)):Danger):(Look.bHot?SlabFillHot:SlabFill);
        LDBroadcastPaint::FillSlab(P,P.Layer+1,Box,Ink);
    }));
    FillContent(Button);
    return Button;
}

ULDCommandButton* LDPopup::Ghost(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,float Scale,float Px,FMargin Pad)
{
    UTextBlock* Label=nullptr;
    ULDCommandButton* Button=Bare(Tree,Caption,MoveTemp(Action),Name,Label);
    Label->SetFont(BodyFont(Px,Scale,true));Label->SetColorAndOpacity(FSlateColor(GhostInk));
    TWeakObjectPtr<ULDCommandButton> Weak(Button);
    Button->SetContent(Painted(Tree,Label,Pad,[Weak](const LDUIPaint::FContext& P)
    {
        const FLook Look=LookOf(Weak);
        const FBox2D Box=Whole(P).ShiftBy(Look.bDown?FVector2D(2.,2.):FVector2D::ZeroVector);
        if(Look.bHot||Look.bDown){LDBroadcastPaint::FillSlab(P,P.Layer,Box,FLinearColor(1,1,1,Look.bDown?.04f:.08f));}
        StrokeSlab(P,P.Layer+1,Box,Look.bOff?Hole:Look.bHot||Look.bFocus?Soft:GhostEdge,Look.bFocus?2.f:1.5f);
    }));
    FillContent(Button);
    return Button;
}

UTextBlock* LDPopup::CaptionOf(ULDCommandButton* Button)
{
    UTextBlock* Found=nullptr;
    if(!Button){return nullptr;}
    TArray<UWidget*> Stack{Button->GetContent()};
    while(!Found&&Stack.Num()>0)
    {
        UWidget* Each=Stack.Pop();
        if(auto* Found1=Cast<UTextBlock>(Each)){Found=Found1;break;}
        if(auto* Panel=Cast<UPanelWidget>(Each)){for(int32 Index=0;Index<Panel->GetChildrenCount();++Index){Stack.Add(Panel->GetChildAt(Index));}}
        else if(auto* Content=Cast<UContentWidget>(Each)){Stack.Add(Content->GetContent());}
    }
    return Found;
}

UWidget* LDPopup::Section(UWidgetTree* Tree,const FString& Caption,float Scale)
{
    auto* Row=Tree->ConstructWidget<UHorizontalBox>();
    auto* Tick=Tree->ConstructWidget<USizeBox>();Tick->SetWidthOverride(7.f);Tick->SetHeightOverride(18.f*Scale);
    Tick->SetContent(PaintOnly(Tree,[](const LDUIPaint::FContext& P){LDBroadcastPaint::FillSlab(P,P.Layer,Whole(P),SlabFill);}));
    Row->AddChildToHorizontalBox(Tick)->SetVerticalAlignment(VAlign_Center);
    UHorizontalBoxSlot* LabelSlot=Row->AddChildToHorizontalBox(Line(Tree,Caption,18.f,Accent,Scale,LDUIFonts::ERole::Strong));
    LabelSlot->SetVerticalAlignment(VAlign_Center);LabelSlot->SetPadding(FMargin(10.f,0.f,0.f,0.f));
    Row->SetVisibility(ESlateVisibility::HitTestInvisible);
    return Row;
}

UWidget* LDPopup::Hairline(UWidgetTree* Tree,const FLinearColor& Color,float Thickness)
{
    auto* Box=Tree->ConstructWidget<USizeBox>();Box->SetHeightOverride(Thickness);
    Box->SetContent(PaintOnly(Tree,[Color](const LDUIPaint::FContext& P){LDBroadcastPaint::Block(P,P.Layer,Whole(P),Color);}));
    Box->SetVisibility(ESlateVisibility::HitTestInvisible);
    return Box;
}

UWidget* LDPopup::DashedHole(UWidgetTree* Tree,float Height)
{
    auto* Box=Tree->ConstructWidget<USizeBox>();Box->SetHeightOverride(Height);
    Box->SetContent(PaintOnly(Tree,[](const LDUIPaint::FContext& P){P.DashedEdge(P.Layer,LDUIPaint::EShape::Rounded,Whole(P),0.f,Hole,1.5f,6.f,5.f);}));
    Box->SetVisibility(ESlateVisibility::HitTestInvisible);
    return Box;
}

ULDCommandButton* LDPopup::RailTab(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,TFunction<bool()> IsOpen,float Scale,float Px,FMargin Pad)
{
    UTextBlock* Label=nullptr;
    ULDCommandButton* Button=Bare(Tree,Caption,MoveTemp(Action),Name,Label);
    Label->SetJustification(ETextJustify::Left);
    const bool bOpen=IsOpen&&IsOpen();
    Label->SetFont(bOpen?TitleFont(Px,Scale):BodyFont(Px,Scale));
    Label->SetColorAndOpacity(FSlateColor(bOpen?SlabInk:FLinearColor(FColor(0xC2,0xC7,0xD3))));
    TWeakObjectPtr<ULDCommandButton> Weak(Button);
    const TSharedRef<LDTween::FFollow> Opened=MakeShared<LDTween::FFollow>();
    Button->SetContent(Painted(Tree,Label,Pad,[Weak,IsOpen,Opened](const LDUIPaint::FContext& P)
    {
        const FLook Look=LookOf(Weak);
        const bool bShown=IsOpen&&IsOpen();
        // The block draws across from the left as the tab opens and leaves the same way.
        const float Across=Opened->To(bShown?1.f:0.f,FPlatformTime::Seconds(),.16);
        if(Across>.001f){const FBox2D Box=Whole(P);LDBroadcastPaint::Block(P,P.Layer,FBox2D(Box.Min,FVector2D(FMath::Lerp(Box.Min.X,Box.Max.X,double(Across)),Box.Max.Y)),SlabFill.CopyWithNewOpacity(bShown?1.f:Across));}
        else if(Look.bHot||Look.bDown){LDBroadcastPaint::Block(P,P.Layer,Whole(P),FLinearColor(1,1,1,.06f));}
        if(Look.bFocus){LDBroadcastPaint::Frame(P,P.Layer+1,Whole(P),bShown?FLinearColor::White:Soft,2.f);}
    }));
    FillContent(Button);
    return Button;
}

void LDPopup::RefreshRailTab(ULDCommandButton* Tab,bool bOpen,float Px,float Scale)
{
    UTextBlock* Label=CaptionOf(Tab);
    if(!Label){return;}
    const FSlateColor Ink(bOpen?SlabInk:FLinearColor(FColor(0xC2,0xC7,0xD3)));
    if(Label->GetColorAndOpacity()!=Ink){Label->SetColorAndOpacity(Ink);}
    const FSlateFontInfo Font=bOpen?TitleFont(Px,Scale):BodyFont(Px,Scale);
    const FSlateFontInfo& Now=Label->GetFont();
    if(Now.Size!=Font.Size||Now.TypefaceFontName!=Font.TypefaceFontName||Now.SkewAmount!=Font.SkewAmount){Label->SetFont(Font);}
}

void LDPopup::PaintSlider(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,bool bHot)
{
    const float F=FMath::Clamp(Fraction,0.f,1.f);
    const double Mid=Box.GetCenter().Y;
    const double ThumbW=14.,Half=ThumbW*.5;
    const FBox2D Track(FVector2D(Box.Min.X+Half,Mid-4.),FVector2D(Box.Max.X-Half,Mid+4.));
    LDBroadcastPaint::Block(P,Layer,Track,Divider);
    const double X=Track.Min.X+(Track.Max.X-Track.Min.X)*F;
    if(F>0.f){LDBroadcastPaint::Block(P,Layer+1,FBox2D(Track.Min,FVector2D(X,Track.Max.Y)),bHot?SlabFillHot:SlabFill);}
    LDBroadcastPaint::FillSlab(P,Layer+2,FBox2D(FVector2D(X-Half,Mid-12.),FVector2D(X+Half,Mid+12.)),FLinearColor::White);
}

void LDPopup::PaintFace(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,bool bDanger,float Alpha)
{
    P.Halo(Layer,LDUIPaint::EShape::Rounded,Box,0.f,FLinearColor(0,0,0,.45f*Alpha),40.f,FVector2D(0.,18.));
    LDBroadcastPaint::Block(P,Layer+1,Box,Face.CopyWithNewOpacity(Face.A*Alpha));
    LDBroadcastPaint::Block(P,Layer+2,FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+TopLine)),(bDanger?Danger:SlabFill).CopyWithNewOpacity(Alpha));
}

LDPopup::FFrame LDPopup::Frame(UWidgetTree* Tree,const FFrameArgs& Args,float Scale)
{
    FFrame Out;
    auto* Column=Tree->ConstructWidget<UVerticalBox>();
    // Head: the title, its sub line, whatever the page adds on the right, then the Esc keycap.
    auto* Head=Tree->ConstructWidget<UHorizontalBox>();
    const bool bPaper=Args.Surface==FFrameArgs::ESurface::Paper;
    Out.Title=Line(Tree,Args.Title,Args.TitlePx,bPaper?LDAstra::Ink:TextInk,Scale,LDUIFonts::ERole::Title);
    Head->AddChildToHorizontalBox(Out.Title)->SetVerticalAlignment(VAlign_Center);
    Out.Sub=Line(Tree,Args.Sub,18.f,Sub,Scale);
    UHorizontalBoxSlot* SubSlot=Head->AddChildToHorizontalBox(Out.Sub);SubSlot->SetVerticalAlignment(VAlign_Center);SubSlot->SetPadding(FMargin(16.f,4.f,0.f,0.f));
    if(Args.Sub.IsEmpty()){Out.Sub->SetVisibility(ESlateVisibility::Collapsed);}
    Head->AddChildToHorizontalBox(Tree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    Out.HeadRight=Tree->ConstructWidget<UHorizontalBox>();
    Head->AddChildToHorizontalBox(Out.HeadRight)->SetVerticalAlignment(VAlign_Center);
    if(Args.OnClose)
    {
        Out.Close=KeyButton(Tree,TEXT("Esc"),Args.OnClose,Args.CloseName,Scale);
        UHorizontalBoxSlot* CloseSlot=Head->AddChildToHorizontalBox(Out.Close);CloseSlot->SetVerticalAlignment(VAlign_Center);CloseSlot->SetPadding(FMargin(16.f,0.f,0.f,0.f));
    }
    Column->AddChildToVerticalBox(Head)->SetPadding(FMargin(36.f,26.f,36.f,18.f));
    Out.Body=Tree->ConstructWidget<UVerticalBox>();
    UVerticalBoxSlot* BodySlot=Column->AddChildToVerticalBox(Out.Body);BodySlot->SetPadding(Args.BodyPad);
    BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    if(Args.bFoot)
    {
        // Foot: a hairline, then the secondary actions on the left and the primary on the right.
        auto* FootColumn=Tree->ConstructWidget<UVerticalBox>();
        FootColumn->AddChildToVerticalBox(Hairline(Tree,Divider));
        auto* Foot=Tree->ConstructWidget<UHorizontalBox>();
        Out.FootLeft=Tree->ConstructWidget<UHorizontalBox>();
        Foot->AddChildToHorizontalBox(Out.FootLeft)->SetVerticalAlignment(VAlign_Center);
        Foot->AddChildToHorizontalBox(Tree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Out.FootRight=Tree->ConstructWidget<UHorizontalBox>();
        Foot->AddChildToHorizontalBox(Out.FootRight)->SetVerticalAlignment(VAlign_Center);
        FootColumn->AddChildToVerticalBox(Foot)->SetPadding(FMargin(36.f,22.f,36.f,22.f));
        Out.Foot=FootColumn;
        UVerticalBoxSlot* FootSlot=Column->AddChildToVerticalBox(FootColumn);
        FootSlot->SetPadding(FMargin(0.f,18.f,0.f,0.f));
    }
    const bool bDanger=Args.bDanger;
    Out.Root=Tree->ConstructWidget<USizeBox>();
    Out.Root->SetWidthOverride(Args.Width);
    if(Args.Height>0.f){Out.Root->SetHeightOverride(Args.Height);}
    Out.Root->SetContent(Painted(Tree,Column,FMargin(0.f,TopLine,0.f,0.f),[bDanger,Surface=Args.Surface](const LDUIPaint::FContext& P)
    {
        if(Surface==FFrameArgs::ESurface::Standard){PaintFace(P,P.Layer,Whole(P),bDanger);return;}
        if(Surface==FFrameArgs::ESurface::Match){LDAstra::GlassPanel(P,P.Layer,Whole(P),0.f,1.2f);return;}
        const bool bLight=Surface==FFrameArgs::ESurface::Paper;
        P.Shape(P.Layer,LDUIPaint::EShape::Rounded,Whole(P),10.f,LDUIPaint::FFill::Solid(bLight?LDAstra::Linen:LDAstra::Ink));
        if(!bLight){P.Frame(P.Layer+1,LDUIPaint::EShape::Rounded,Whole(P),LDAstra::Muted.CopyWithNewOpacity(.26f),1.f,10.f);}
    }));
    return Out;
}

UBorder* LDPopup::ShadeLayer(UWidgetTree* Tree,float Opacity)
{
    auto* Layer=Tree->ConstructWidget<UBorder>();
    Layer->SetBrushColor(Shade.CopyWithNewOpacity(Opacity));
    Layer->SetHorizontalAlignment(HAlign_Center);Layer->SetVerticalAlignment(VAlign_Center);
    return Layer;
}

FString LDPopup::NumberMarkup(const FString& Source)
{
    FString Out;
    const auto Escape=[](TCHAR C)->FString
    {
        if(C==TEXT('<')){return TEXT("&lt;");}
        if(C==TEXT('>')){return TEXT("&gt;");}
        if(C==TEXT('&')){return TEXT("&amp;");}
        return FString::Chr(C);
    };
    int32 Index=0;
    while(Index<Source.Len())
    {
        const TCHAR C=Source[Index];
        const bool bSign=(C==TEXT('+')||C==TEXT('-')||C==TEXT('−')||C==TEXT('×'))&&Index+1<Source.Len()&&IsDigit(Source[Index+1]);
        if(IsDigit(C)||bSign)
        {
            int32 End=Index+(bSign?1:0);
            while(End<Source.Len()&&(IsDigit(Source[End])||(Source[End]==TEXT('.')&&End+1<Source.Len()&&IsDigit(Source[End+1])))){++End;}
            while(End<Source.Len()&&(Source[End]==TEXT('%')||Source[End]==TEXT('×'))){++End;}
            int32 Unit=End;
            while(Unit<Source.Len()&&Source[Unit]==TEXT(' ')){++Unit;}
            if(Unit<Source.Len()&&(Source[Unit]==TEXT('米')||Source[Unit]==TEXT('秒'))){End=Unit+1;}
            Out+=TEXT("<n>");
            for(int32 Each=Index;Each<End;++Each){Out+=Escape(Source[Each]);}
            Out+=TEXT("</>");
            Index=End;
            continue;
        }
        Out+=Escape(C);
        ++Index;
    }
    return Out;
}

UDataTable* LDPopup::NumberStyles(UObject* Outer,float Px,const FLinearColor& Color,float Scale)
{
    auto* Styles=NewObject<UDataTable>(Outer);
    Styles->RowStruct=FRichTextStyleRow::StaticStruct();
    FRichTextStyleRow Plain;
    Plain.TextStyle.SetFont(BodyFont(Px,Scale));
    Plain.TextStyle.SetColorAndOpacity(FSlateColor(Color));
    Styles->AddRow(TEXT("Default"),Plain);
    FRichTextStyleRow Number=Plain;
    Number.TextStyle.SetFont(BodyFont(Px,Scale,true));
    Number.TextStyle.SetColorAndOpacity(FSlateColor(Accent));
    Styles->AddRow(TEXT("n"),Number);
    return Styles;
}

URichTextBlock* LDPopup::RichLine(UWidgetTree* Tree,UDataTable* Styles,const FString& Source)
{
    auto* Rich=Tree->ConstructWidget<URichTextBlock>();
    Rich->SetTextStyleSet(Styles);
    Rich->SetAutoWrapText(true);
    Rich->SetText(FText::FromString(NumberMarkup(Source)));
    return Rich;
}
