#pragma once
#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

enum class ELDMonsterShape : uint8 { Cone, Circle, Line };
struct FLDMonsterArea
{
    ELDMonsterShape Shape=ELDMonsterShape::Cone;
    FVector Origin=FVector::ZeroVector;
    FVector Direction=FVector::ForwardVector;
    double Range=0,Radius=0,Angle=0;
    int64 DelayMs=0,RatioBp=0;
};
namespace LDMonsterRules
{
    LOCKDOWN_API TArray<FLDMonsterArea> Areas(const FLDDemoMonsterSkill& Skill,uint8 Stage,const FVector& Origin,const FVector& Target);
    LOCKDOWN_API bool Contains(const FLDMonsterArea& Area,const FVector& Point);

    // 厨子狂暴 (2026-12-20 playtest ask: the lower its health, the stronger and wilder): the Boss (画饼老板, the chef body) goes
    // through three frenzy stages as its health falls to FrenzyAtBp of its maximum; each raises its attack speed, move speed
    // and attack (AD) by the stage's share. Server-side temporary bonuses (ALDCombatDirector::RefreshTemporary); a stage shows
    // as the camp's enraged status. Cloud-set values pending the PO's live check.
    inline constexpr int64 FrenzyAtBp[3]={7000,4000,1500};
    inline constexpr int64 FrenzyAttackSpeedBp[3]={1500,3500,6000};
    inline constexpr int64 FrenzyMoveSpeedBp[3]={1000,2000,3000};
    inline constexpr int64 FrenzyAttackBp[3]={1000,2500,4500};
    // 0 above the first threshold, else 1..3.
    LOCKDOWN_API uint8 BossFrenzyStage(int64 HpP2,int64 MaxHpP2);
}
