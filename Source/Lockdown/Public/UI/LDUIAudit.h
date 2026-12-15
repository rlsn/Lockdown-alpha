#pragma once

#include "CoreMinimal.h"

class FSlateWindowElementList;

// Live UI layout audit (-LDUIAudit): reads every text, icon and button the game window really paints, frame by frame, and
// reports texts that overlap each other, cross an icon or a button that is not theirs, are cut off by their clip or run off
// the window. Development and Debug builds only (Slate debugging).
namespace LDUIAudit
{
    // One painted text run, in window pixels.
    struct FTextItem
    {
        FBox2D Rect=FBox2D(ForceInit);    // the whole run
        FBox2D Visible=FBox2D(ForceInit); // what its clip and the window leave of it
        FString Text;
        FString Surface;                  // the user widget class that painted it
        const void* Owner=nullptr;        // the Slate widget that painted it
        const void* Button=nullptr;       // the innermost button whose content painted it
        bool bTextWidget=false;           // Owner is a text block: its own lines and shadow never count against each other
        int32 Layer=0;
    };
    // What a text must not cross: a painted picture (a textured image or mesh of icon size), a Slate button, or an opaque
    // panel of another surface painted above the text.
    enum class ETarget : uint8 { Icon, Button, Panel };
    struct FTarget
    {
        FBox2D Rect=FBox2D(ForceInit);
        FBox2D Visible=FBox2D(ForceInit);
        FString Name;
        FString Surface;
        const void* Owner=nullptr;        // a button: the button widget itself
        ETarget Kind=ETarget::Icon;
        int32 Layer=0;
    };
    // An opaque box painted above lower layers: what it fully covers is hidden, not overlapping.
    struct FCover
    {
        FBox2D Rect=FBox2D(ForceInit);
        int32 Layer=0;
    };
    enum class EKind : uint8 { Overlap, Clipped, Offscreen, OverIcon, OverButton, UnderPanel };
    struct FProblem
    {
        EKind Kind=EKind::Overlap;
        int32 A=INDEX_NONE;
        int32 B=INDEX_NONE; // Overlap: a text; OverIcon, OverButton and UnderPanel: a target
    };

    LOCKDOWN_API const TCHAR* KindName(EKind Kind);
    LOCKDOWN_API bool IsHidden(const FTextItem& Text,TConstArrayView<FCover> Covers);
    LOCKDOWN_API TArray<FProblem> FindProblems(TConstArrayView<FTextItem> Texts,TConstArrayView<FTarget> Targets,TConstArrayView<FCover> Covers,FVector2D Window);

    struct FReport
    {
        EKind Kind=EKind::Overlap;
        FTextItem A;
        TOptional<FTextItem> B;
        TOptional<FTarget> Target;
    };
    // Reports each problem once per run, after it stays on screen PersistSec: a tween passing through is no layout bug.
    // Digits do not tell problems apart, so a ticking number reports once.
    class LOCKDOWN_API FTracker
    {
    public:
        static constexpr double PersistSec=0.3;
        static constexpr double GapSec=0.2;
        TArray<FReport> Update(TConstArrayView<FTextItem> Texts,TConstArrayView<FTarget> Targets,TConstArrayView<FProblem> Problems,double Now);
        static FString KeyOf(const FProblem& Problem,TConstArrayView<FTextItem> Texts,TConstArrayView<FTarget> Targets);
    private:
        struct FSeen { double First=0.; double Last=0.; bool bReported=false; };
        TMap<FString,FSeen> Seen;
    };

    // Records the texts, pictures, buttons and opaque boxes one Slate element list receives between BeginList and Gather.
    // Without Slate debugging (Test and Shipping) it records nothing.
    class LOCKDOWN_API FCollector
    {
    public:
        FCollector();
        ~FCollector();
        FCollector(const FCollector&)=delete;
        FCollector& operator=(const FCollector&)=delete;
        static bool IsAvailable();
        void BeginList(const FSlateWindowElementList& List);
        bool IsCollecting(const FSlateWindowElementList& List) const;
        void Gather(const FSlateWindowElementList& List,TArray<FTextItem>& OutTexts,TArray<FTarget>& OutTargets,TArray<FCover>& OutCovers);
    private:
        struct FImpl;
        TUniquePtr<FImpl> Impl;
    };

    // Surfaces anchored to the world (nameplates, damage numbers, the minimap's map): they slide past the window and their
    // panel edges by design, so their runs are never clipped or offscreen problems. Their overlaps are audited.
    LOCKDOWN_API bool IsWorldAnchored(const FString& Surface);
    // Floating damage and heal numbers pile on each other and pop over the nameplates by design; against anything else
    // (the fixed HUD) they are audited.
    LOCKDOWN_API bool IsCrowdedByDesign(const FString& A,const FString& B);
}
