#pragma once

#include "CoreMinimal.h"
namespace LDUIPaint { struct FContext; }

// Opt-in surfaces only: the workshop and its shared widgets retain their broadcast inks.
namespace LDAstra
{
    void GlassPanel(const LDUIPaint::FContext& Paint,int32 Layer,const FBox2D& Box,float Lit=0.f,float Opacity=1.f);
    inline const FLinearColor Ink(FColor(12,26,34));
    inline const FLinearColor Deep(FColor(9,21,27));
    inline const FLinearColor Linen(FColor(245,243,231));
    inline const FLinearColor Paper(FColor(238,239,231));
    inline const FLinearColor Hot(FColor(255,120,69));
    inline const FLinearColor Hit(FColor(255,182,148));
    inline const FLinearColor Muted(FColor(183,199,201));
    inline const FLinearColor Slate(FColor(81,97,106));
    inline const FLinearColor Dim(FColor(25,45,54));
    inline const FLinearColor Mint(FColor(103,230,170));
    inline const FLinearColor Gold(FColor(255,207,99));
    inline const FLinearColor Sky(FColor(159,220,254));
    inline const FLinearColor Bad(FColor(255,148,127));
}
