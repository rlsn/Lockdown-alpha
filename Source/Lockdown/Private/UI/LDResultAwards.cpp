#include "UI/LDResultAwards.h"

TArray<LDResultAwards::FAward> LDResultAwards::Of(TConstArrayView<FFigures> Rows)
{
    TArray<FAward> Out;
    if(Rows.Num()<2){return Out;}
    const auto Figure=[](const FFigures& Row,EKind Kind)->int64
    {
        switch(Kind)
        {
        case EKind::Damage: return Row.bCombat?FMath::RoundToInt64(Row.Damage):0;
        case EKind::Taken: return Row.bCombat?FMath::RoundToInt64(Row.Taken):0;
        case EKind::Kills: return Row.Kills;
        case EKind::Assists: return Row.Assists;
        default: return 0;
        }
    };
    for(int32 Each=0;Each<int32(EKind::Count);++Each)
    {
        const EKind Kind=EKind(Each);
        int64 Best=0;
        for(const FFigures& Row:Rows){Best=FMath::Max(Best,Figure(Row,Kind));}
        if(Best<=0){continue;}
        TArray<int32> Holders;
        for(int32 Row=0;Row<Rows.Num();++Row){if(Figure(Rows[Row],Kind)==Best){Holders.Add(Row);}}
        if(Holders.Num()>2){continue;}
        for(const int32 Row:Holders){Out.Add({Kind,Row});}
    }
    return Out;
}

const TCHAR* LDResultAwards::Word(EKind Kind)
{
    switch(Kind)
    {
    case EKind::Damage: return TEXT("伤害最高");
    case EKind::Taken: return TEXT("最能扛");
    case EKind::Kills: return TEXT("击杀最多");
    case EKind::Assists: return TEXT("助攻最多");
    default: return TEXT("");
    }
}
