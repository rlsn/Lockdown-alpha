#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "UI/LDTween.h"
#include "UI/LDUIPaint.h"

// Painted feedback of the interface: the material finish of a bar, the burst and sheen of something that became ready, the
// low-health vignette, flying points and waiting placeholders. Vertex-coloured shapes in a widget's own paint pass; every
// effect answers one game event or state, stays near what it is about and is over in well under a second.
namespace LDFx
{
    // A band of light over a 12 degree slab (or a square box when bLean is false), its centre At (0..1) along the box and
    // HalfWidth units to each side, cut to the box.
    LOCKDOWN_API void Band(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float At,float HalfWidth,const FLinearColor& Ink,bool bLean=true);
    // The finish over a bar's fill: lit above, shaded below, and a slow band of light running through it.
    LOCKDOWN_API void Gloss(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Fill,double Time,bool bLean=true,float Strength=1.f);
    // One band of light crossing the box once; nothing after Duration.
    LOCKDOWN_API void Sheen(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,double Age,const FLinearColor& Ink=FLinearColor(1,1,1,.7f),
        double Duration=LDMotionTokens::Sheen,bool bLean=false);
    // A frame that leaves the box outwards and fades; nothing outside 0..Duration.
    LOCKDOWN_API void Burst(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Ink,double Age,float Scale=LDMotionTokens::BurstScale,
        double Duration=LDMotionTokens::Ring,float Width=2.5f,bool bRound=false);
    // The bright edge where a bar was just cut.
    LOCKDOWN_API void Cut(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,double Age,double Duration=.28);
    // The lit hand of a clock sweep from the box's centre, Fraction (0..1) of a turn clockwise from twelve, cut to the box.
    LOCKDOWN_API void Hand(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,const FLinearColor& Ink);
    // A frame drawn clockwise from the top middle, Fraction (0..1) of the way round.
    LOCKDOWN_API void FrameProgress(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,const FLinearColor& Ink,float Width=3.f);
    // Four corner brackets round the box, Gap units outside it.
    LOCKDOWN_API void Brackets(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Gap,const FLinearColor& Ink,float Arm=14.f,float Width=3.f);
    // Colour gathering at the edges of the whole layer, clear over the middle.
    LOCKDOWN_API void Vignette(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,const FLinearColor& Ink);
    // A heart's double beat (0..1) repeating every Period seconds.
    LOCKDOWN_API float Heartbeat(double Time,double Period=1.15);
    // A small glowing point.
    LOCKDOWN_API void Orb(const LDUIPaint::FContext& P,int32 Layer,FVector2D At,const FLinearColor& Ink,float Radius=4.5f);
    // Where something flying From..To along an arc is at T (0..1); Lift bends the path up, Side sideways.
    LOCKDOWN_API FVector2D Flight(FVector2D From,FVector2D To,float T,float Lift=160.f,float Side=0.f);
    // A block standing in for content still on its way, with a slow band of light.
    LOCKDOWN_API void Waiting(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,double Time);
    // The frame behind this layer, blurred (Slate's own post-process blur). For held, short-lived pages only: it costs a
    // full-screen pass, so nothing that stays up during play uses it.
    LOCKDOWN_API void Blur(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,float Strength);
}
