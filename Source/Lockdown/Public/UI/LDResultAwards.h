#pragma once
#include "CoreMinimal.h"

// The results table's gold stamps: the seat that leads a column of the standings, read from the columns themselves.
namespace LDResultAwards
{
    enum class EKind : uint8 { Damage, Taken, Kills, Assists, Count };
    // One seat's figures as its row shows them; bCombat false: the row has no damage figures.
    struct FFigures
    {
        double Damage=0.,Taken=0.;
        int64 Kills=0,Assists=0;
        bool bCombat=false;
    };
    struct FAward
    {
        EKind Kind=EKind::Damage;
        int32 Row=INDEX_NONE;
    };
    // The stamps in the order they land: per kind every row holding the column's highest figure as the table prints it. A column
    // nobody scored in has none, and neither has one more than two rows share or a table of a single row.
    LOCKDOWN_API TArray<FAward> Of(TConstArrayView<FFigures> Rows);
    // 伤害最高, 最能扛, 击杀最多, 助攻最多.
    LOCKDOWN_API const TCHAR* Word(EKind Kind);
    // When the stamp at Index lands, in seconds after the page shows: after the figures have counted up, one after another.
    inline double LandsAt(int32 Index){return .5+.52*Index;}
    inline constexpr double StampSeconds=.26;
}
