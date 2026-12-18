#pragma once

#include "CoreMinimal.h"
#include "UI/LDUIFonts.h"
#include "UI/LDUIPaint.h"

class UBorder;
class UDataTable;
class UHorizontalBox;
class ULDCommandButton;
class URichTextBlock;
class USizeBox;
class UTextBlock;
class UVerticalBox;
class UWidget;
class UWidgetTree;

// The popup kit (menus and popups redesign, PO 2026-12-12): one set of parts every dialog and full page outside the build
// page and the main menu is made of. A dark translucent face under an orange top line, no outline; a bold italic title; the
// primary action is the orange leaning slab at the bottom right (the red one when it ends something), the others outlined
// leaning buttons at the bottom left; an Esc keycap at the top right closes. Sizes are 1080p pixels times the local text
// scale where they are type. Local presentation only; no rule or value lives here.
namespace LDPopup
{
    // Tokens (the mocks' palette).
    inline const FLinearColor Face=FLinearColor(FColor(0x0F,0x11,0x17)).CopyWithNewOpacity(.95f);
    inline const FLinearColor Divider=FLinearColor(FColor(0x27,0x2B,0x36));
    inline const FLinearColor RowRule=FLinearColor(FColor(0x22,0x26,0x30));
    inline const FLinearColor Tile=FLinearColor(FColor(0x12,0x14,0x1B));
    inline const FLinearColor Field=FLinearColor(FColor(0x0A,0x0B,0x0F));
    inline const FLinearColor FieldEdge=FLinearColor(FColor(0x34,0x39,0x47));
    inline const FLinearColor Hole=FLinearColor(FColor(0x2C,0x31,0x3D));
    inline const FLinearColor TextInk=FLinearColor(FColor(0xEE,0xF0,0xF4));
    inline const FLinearColor Soft=FLinearColor(FColor(0xC9,0xCE,0xDB));
    inline const FLinearColor Sub=FLinearColor(FColor(0x8D,0x93,0xA3));
    inline const FLinearColor Faint=FLinearColor(FColor(0x5D,0x63,0x73));
    inline const FLinearColor GhostEdge=FLinearColor(FColor(0x45,0x4B,0x5A));
    inline const FLinearColor GhostInk=FLinearColor(FColor(0xD5,0xD9,0xE3));
    inline const FLinearColor SlabFill=FLinearColor(FColor(0xFF,0x6A,0x1A));
    inline const FLinearColor SlabFillHot=FLinearColor(FColor(0xFF,0x8A,0x3D));
    inline const FLinearColor SlabInk=FLinearColor(FColor(0x11,0x11,0x11));
    inline const FLinearColor Danger=FLinearColor(FColor(0xE5,0x34,0x3F));
    inline const FLinearColor Accent=FLinearColor(FColor(0xFF,0x8A,0x3D));
    inline const FLinearColor Shade=FLinearColor(FColor(0x06,0x07,0x0A)).CopyWithNewOpacity(.62f);

    // The three widths: a confirmation, a form, a full page.
    inline constexpr float ConfirmWidth=700.f;
    inline constexpr float FormWidth=1080.f;
    inline constexpr float PageWidth=1400.f;
    inline constexpr float TopLine=4.f;

    // Fonts at a 1080p pixel size times the text scale: the heavy italic title, body (regular or bold) and the condensed
    // italic numerals of the build page.
    LOCKDOWN_API FSlateFontInfo TitleFont(float Px,float Scale);
    LOCKDOWN_API FSlateFontInfo BodyFont(float Px,float Scale,bool bBold=false);
    LOCKDOWN_API FSlateFontInfo NumFont(float Px,float Scale);

    // A text line: Role Title is the heavy italic face, Figure the numerals.
    LOCKDOWN_API UTextBlock* Line(UWidgetTree* Tree,const FString& Value,float Px,const FLinearColor& Color,float Scale,
        LDUIFonts::ERole Role=LDUIFonts::ERole::Body,bool bWrap=false);

    // A keycap naming a key ("Esc", "B", "1", "鼠标右键").
    LOCKDOWN_API UWidget* Key(UWidgetTree* Tree,const FString& Label,float Scale);
    // A keycap that is a button (the Esc close at a dialog's top right).
    LOCKDOWN_API ULDCommandButton* KeyButton(UWidgetTree* Tree,const FString& Label,TFunction<void()> Action,FName Name,float Scale);

    // The actions. Primary: the orange leaning slab; Danger: the red one. Ghost: the outlined leaning button.
    enum class ESlab : uint8 { Primary, Danger };
    LOCKDOWN_API ULDCommandButton* Slab(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,float Scale,
        ESlab Kind=ESlab::Primary,float Px=26.f,FMargin Pad=FMargin(46.f,13.f));
    LOCKDOWN_API ULDCommandButton* Ghost(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,float Scale,
        float Px=20.f,FMargin Pad=FMargin(28.f,11.f));
    // A slab's or ghost's caption (to rename it later).
    LOCKDOWN_API UTextBlock* CaptionOf(ULDCommandButton* Button);

    // A section heading: the orange leaning tick and the orange label.
    LOCKDOWN_API UWidget* Section(UWidgetTree* Tree,const FString& Caption,float Scale);
    // A horizontal hairline.
    LOCKDOWN_API UWidget* Hairline(UWidgetTree* Tree,const FLinearColor& Color=Divider,float Thickness=1.f);
    // A dashed empty place (a codex cell, a past match not there yet).
    LOCKDOWN_API UWidget* DashedHole(UWidgetTree* Tree,float Height);

    // A tab of a vertical rail: the open tab is the orange block with its caption ink and italic heavy.
    LOCKDOWN_API ULDCommandButton* RailTab(UWidgetTree* Tree,const FString& Caption,TFunction<void()> Action,FName Name,
        TFunction<bool()> IsOpen,float Scale,float Px=24.f,FMargin Pad=FMargin(30.f,16.f));
    // Restyles a rail tab's caption after the open tab changed (ink and heavy italic when open).
    LOCKDOWN_API void RefreshRailTab(ULDCommandButton* Tab,bool bOpen,float Px,float Scale);

    // A thick slider: a dark 8 px track, the orange fill and a white leaning thumb, all inside Box.
    LOCKDOWN_API void PaintSlider(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,bool bHot);

    // A dialog: the face, its top line, a head row (title, optional sub line, room for more on the right, the Esc keycap),
    // the body and a foot row under a hairline (left group, a spring, right group). Height 0 sizes to the content.
    struct FFrame
    {
        USizeBox* Root=nullptr;
        UTextBlock* Title=nullptr;
        UTextBlock* Sub=nullptr;
        UHorizontalBox* HeadRight=nullptr;
        ULDCommandButton* Close=nullptr;
        UVerticalBox* Body=nullptr;
        UWidget* Foot=nullptr;
        UHorizontalBox* FootLeft=nullptr;
        UHorizontalBox* FootRight=nullptr;
    };
    struct FFrameArgs
    {
        enum class ESurface : uint8 { Standard, Guide, Match, Paper };
        ESurface Surface=ESurface::Standard;
        FString Title;
        FString Sub;
        float Width=ConfirmWidth;
        float Height=0.f;
        float TitlePx=38.f;
        bool bDanger=false;
        bool bFoot=true;
        // Without OnClose there is no Esc keycap.
        TFunction<void()> OnClose;
        FName CloseName=NAME_None;
        FMargin BodyPad=FMargin(36.f,0.f,36.f,0.f);
    };
    LOCKDOWN_API FFrame Frame(UWidgetTree* Tree,const FFrameArgs& Args,float Scale);
    // The face alone (for a panel built around its own layout): face fill and the top line in Box.
    LOCKDOWN_API void PaintFace(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,bool bDanger=false,float Alpha=1.f);

    // The shade behind a centred dialog.
    LOCKDOWN_API UBorder* ShadeLayer(UWidgetTree* Tree,float Opacity=.62f);

    // A sentence whose numbers stand out: every number run (an optional sign, digits, a decimal part, % or ×, and a 米 or 秒
    // after it) wrapped as <n>…</>. Literal angle brackets are escaped.
    LOCKDOWN_API FString NumberMarkup(const FString& Text);
    // The style set for NumberMarkup lines: the default run in Color, <n> runs bold in the accent orange.
    LOCKDOWN_API UDataTable* NumberStyles(UObject* Outer,float Px,const FLinearColor& Color,float Scale);
    LOCKDOWN_API URichTextBlock* RichLine(UWidgetTree* Tree,UDataTable* Styles,const FString& Text);
}
