#pragma once
#include "CoreMinimal.h"
#include "Containers/StaticArray.h"
#include "UI/LDUIPaint.h"

struct FLDCombatOwnerView;
struct FLDDemoContentDefinitions;
struct FLDPracticeCourseRow;
struct FLDProgressionView;

// 练功场's five steps (LDTerms::PracticeSteps), each ticked once by what the player really did: a skill released, a card on
// the build, a recipe completed, the turf sprayed full and a badge handed in (FLDPracticeCourse).
namespace LDPracticeSteps
{
    inline constexpr int32 Count=5;
    using FFacts=TStaticArray<bool,Count>;

    // What the own projections and the field's public course say now; a projection that is not here proves nothing.
    LOCKDOWN_API FFacts Read(const FLDCombatOwnerView* Combat,const FLDProgressionView* Progression,const FLDDemoContentDefinitions* Content,
        const FLDPracticeCourseRow* Course);

    // A step stays done: a later basic attack or a removed card takes nothing back. In any order; the first one open is next.
    struct LOCKDOWN_API FTracker
    {
        // True when a step was ticked by this reading.
        bool Observe(const FFacts& Facts,double Now);
        bool IsDone(int32 Step) const {return Step>=0&&Step<Count&&DoneAt[Step]>=0.;}
        int32 Next() const;
        double DoneAt[Count]={-1.,-1.,-1.,-1.,-1.};
    };

    inline const FVector2D CardSize(330.,312.);
    LOCKDOWN_API void Paint(const LDUIPaint::FContext& P,const FTracker& Steps,double Now);
}
