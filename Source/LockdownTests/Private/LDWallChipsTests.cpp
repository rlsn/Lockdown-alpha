#include "Character/LDWallChips.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWallChipsPoolTest,"Lockdown.Rules.WallChips.PoolCapAndCleanup",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWallChipsPoolTest::RunTest(const FString& Parameters)
{
    using namespace LDWallChips;
    // A slam throws more chips the harder it is, never more than MaxPerSlam, fewer with reduced effects and none at 0.
    TestEqual(TEXT("A graze still throws a few chips"),CountFor(0.f,1.f),5);
    TestEqual(TEXT("The hardest slam throws the per-slam cap"),CountFor(1.f,1.f),MaxPerSlam);
    TestEqual(TEXT("Out-of-range strength stays under the cap"),CountFor(50.f,4.f),MaxPerSlam);
    TestTrue(TEXT("Reduced effects throw fewer chips"),CountFor(1.f,.45f)<CountFor(1.f,1.f)&&CountFor(1.f,.45f)>=1);
    TestEqual(TEXT("No effect strength, no chips"),CountFor(1.f,0.f),0);
    TestEqual(TEXT("A NaN strength throws nothing"),CountFor(NAN,1.f),0);
    TestTrue(TEXT("The pool holds several slams"),PoolSize>=2*MaxPerSlam);

    // Slot choice: a free slot first, else the oldest live chip; nothing in an empty pool.
    TestEqual(TEXT("Empty pool"),PickSlot(TConstArrayView<FChip>()),int32(INDEX_NONE));
    TArray<FChip> Pool;
    Pool.SetNum(PoolSize);
    FRandomStream Random(7);
    // Four hardest slams in a row, a tenth of a second apart, against a 30-slot pool: never more than PoolSize live, and
    // each later slam takes the oldest chips once the pool is full.
    const double Floor=100.;
    const FVector Contact(0.,0.,Floor);
    float MaxLive=0.f;
    for(int32 Slam=0;Slam<4;++Slam)
    {
        for(int32 Index=0;Index<CountFor(1.f,1.f);++Index)
        {
            const int32 Slot=PickSlot(Pool);
            if(!TestTrue(TEXT("A slot is always found"),Pool.IsValidIndex(Slot))){return false;}
            if(Pool[Slot].IsLive())
            {
                float Oldest=0.f;
                for(const FChip& Chip:Pool){Oldest=FMath::Max(Oldest,Chip.Age);}
                TestEqual(TEXT("A full pool gives up its oldest chip"),Pool[Slot].Age,Oldest);
            }
            Launch(Pool[Slot],Contact+FVector(0.,0.,90.),FVector(0.,-1.,0.),1.f,Floor,uint8(Index),Random);
            TestTrue(TEXT("A launched chip is live"),Pool[Slot].IsLive()&&Pool[Slot].Life<=LifeSeconds);
            TestTrue(TEXT("It flies off the wall's face"),Pool[Slot].Velocity.Y<0.);
            TestTrue(TEXT("Its variant is a known mesh"),Pool[Slot].Variant<VariantCount);
        }
        int32 Live=0;
        for(const FChip& Chip:Pool){Live+=Chip.IsLive()?1:0;}
        MaxLive=FMath::Max(MaxLive,float(Live));
        for(int32 Frame=0;Frame<6;++Frame){for(FChip& Chip:Pool){Step(Chip,1.f/60.f);}}
    }
    TestTrue(TEXT("The pool cap holds"),MaxLive<=float(PoolSize));
    TestEqual(TEXT("A full pool was reached"),MaxLive,float(PoolSize));

    // Every chip falls, never sinks under the floor, settles, shrinks away and frees its slot within a second.
    double Lowest=TNumericLimits<double>::Max();
    float Elapsed=0.f;
    int32 Live=PoolSize;
    while(Live>0&&Elapsed<2.f)
    {
        Live=0;
        for(FChip& Chip:Pool)
        {
            if(Step(Chip,1.f/60.f)){++Live;Lowest=FMath::Min(Lowest,Chip.At.Z);}
        }
        Elapsed+=1.f/60.f;
    }
    TestEqual(TEXT("Every chip is gone"),Live,0);
    TestTrue(TEXT("Within a second of the last slam"),Elapsed<=LifeSeconds+.05f);
    TestTrue(TEXT("No chip sinks under the floor"),Lowest>=Floor+RestLiftCm-.01);
    for(const FChip& Chip:Pool)
    {
        TestFalse(TEXT("Its slot is free"),Chip.IsLive());
        TestEqual(TEXT("A free chip draws nothing"),DrawnScale(Chip),0.f);
    }

    // One chip on its own: it lands and comes to rest before its life ends, and shrinks only at the end.
    FChip Chip;
    Launch(Chip,Contact+FVector(0.,0.,60.),FVector(1.,0.,0.),.5f,Floor,0,Random);
    const float Full=Chip.Scale;
    bool bRested=false;
    for(int32 Frame=0;Frame<120&&Chip.IsLive();++Frame)
    {
        if(Chip.Age<Chip.Life-FadeSeconds){TestEqual(TEXT("Full size before the fade"),DrawnScale(Chip),Full);}
        Step(Chip,1.f/60.f);
        bRested|=Chip.bResting;
    }
    TestTrue(TEXT("It settled on the floor"),bRested);
    TestFalse(TEXT("And then went"),Chip.IsLive());
    return true;
}

#endif
