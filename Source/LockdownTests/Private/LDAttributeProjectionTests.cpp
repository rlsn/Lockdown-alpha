#include "Combat/LDAttributeProjection.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/LDTacticalRules.h"
#include "Development/LDDemoContentJson.h"
#include "Development/LDDemoContentMath.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

namespace LDAttributeProjectionTests
{
namespace
{
using EAttribute = ELDProjectedAttribute;
using EError = ELDAttributeProjectionError;

// Reads the producer-exported approved_base only; there is no live-data fallback.
bool ReadAttributeFixture(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Out)
{
    if (!LDTestApprovedFixture::Read(Test, Out))
    {
        return false;
    }
    const FLDDemoContentParameters& P = Out->Get().Parameters;
    const FLDDemoProgressionDefinition& Progression = Out->Get().Progression;
    return Test.TestTrue(TEXT("Fixture carries the approved first-play attribute parameters"),
        P.MaxHP.BaseP2 == 86000 && P.MaxHP.PerLevelP2 == 12500 && P.Momentum.CombatPerSec.Numerator == 5 && P.Momentum.CombatPerSec.Denominator == 1
        && P.AD.BaseP2 == 7000 && P.AD.PerLevelP2 == 320 && P.Resist.BaseP2 == 1800
        && P.AttackSpeed.Base.Numerator == 17 && P.AttackSpeed.Base.Denominator == 20 && P.AttackSpeedPerLevelBp == 200
        && P.MoveSpeedCmPerSec.Base.Numerator == 240 && P.MoveSpeedCmPerSec.Base.Denominator == 1
        && P.AttackRangeCm.Base.Numerator == 250 && P.AttackRangeCm.Base.Denominator == 1
        && Progression.MaxLevel == 16 && Progression.ActiveSlots == 3);
}

FLDDemoRational MakeRational(int64 Numerator, int64 Denominator = 1)
{
    FLDDemoRational Result;
    Result.Numerator = Numerator;
    Result.Denominator = Denominator;
    return Result;
}

FLDAttributeBuildValues MakeBuild(uint8 Level, TArray<FLDStatPointsValue> Points = {})
{
    return FLDAttributeBuildValues(Level, MoveTemp(Points));
}

struct FExpectedAttributes
{
    int64 MaxHPP2 = 0;
    int64 ADP2 = 0;
    int64 APP2 = 0;
    int64 ResistP2 = 0;
    FLDDemoRational AttackSpeed;
    FLDDemoRational MoveSpeedCmPerSec;
    FLDDemoRational AttackRangeCm;
    FLDDemoRational HPRegenPerSec;
    FLDDemoRational MomentumRegenPerSec = MakeRational(5);
    int64 CritChanceBp = 0;
    int64 CooldownHasteP2 = 0;
};

// Approved CONTENT_AND_BALANCE section 3.2 values for an unequipped character without choices.
FExpectedAttributes ApprovedLevel(int32 Level)
{
    FExpectedAttributes Expected;
    Expected.MoveSpeedCmPerSec = MakeRational(240);
    Expected.AttackRangeCm = MakeRational(250);
    switch (Level)
    {
    case 1:
        Expected.MaxHPP2 = 86000; Expected.ADP2 = 7000;
        Expected.ResistP2 = 1800; Expected.AttackSpeed = MakeRational(17, 20);
        Expected.HPRegenPerSec = MakeRational(8, 5);
        break;
    case 2:
        Expected.MaxHPP2 = 105395; Expected.ADP2 = 7320;
        Expected.ResistP2 = 1900; Expected.AttackSpeed = MakeRational(867, 1000);
        Expected.HPRegenPerSec = MakeRational(43, 25);
        break;
    case 4:
        Expected.MaxHPP2 = 149435; Expected.ADP2 = 7960;
        Expected.ResistP2 = 2100; Expected.AttackSpeed = MakeRational(901, 1000);
        Expected.HPRegenPerSec = MakeRational(49, 25);
        break;
    case 5:
        Expected.MaxHPP2 = 174080; Expected.ADP2 = 8280;
        Expected.ResistP2 = 2200; Expected.AttackSpeed = MakeRational(459, 500);
        Expected.HPRegenPerSec = MakeRational(52, 25);
        break;
    case 6:
        Expected.MaxHPP2 = 200475; Expected.ADP2 = 8600;
        Expected.ResistP2 = 2300; Expected.AttackSpeed = MakeRational(187, 200);
        Expected.HPRegenPerSec = MakeRational(11, 5);
        break;
    case 10:
        Expected.MaxHPP2 = 323555; Expected.ADP2 = 9880;
        Expected.ResistP2 = 2700; Expected.AttackSpeed = MakeRational(1003, 1000);
        Expected.HPRegenPerSec = MakeRational(67, 25);
        break;
    default:
        break;
    }
    return Expected;
}

bool ExpectRational(FAutomationTestBase& Test, const FString& What, const FLDDemoRational& Actual,
    const FLDDemoRational& Expected)
{
    bool bGood = Test.TestEqual(What + TEXT(" numerator"), Actual.Numerator, Expected.Numerator);
    bGood &= Test.TestEqual(What + TEXT(" denominator"), Actual.Denominator, Expected.Denominator);
    return bGood;
}

bool ExpectTerms(FAutomationTestBase& Test, const FString& What, const FLDAttributeTerms& Terms,
    const FLDDemoRational& Flat, const FLDDemoRational& AdditiveRatio)
{
    bool bGood = ExpectRational(Test, What + TEXT(" flat"), Terms.Flat, Flat);
    bGood &= ExpectRational(Test, What + TEXT(" additive ratio"), Terms.AdditiveRatio, AdditiveRatio);
    return bGood;
}

bool ExpectAttributes(FAutomationTestBase& Test, const FString& Label, const FLDProjectedAttributes& Actual,
    const FExpectedAttributes& Expected)
{
    bool bGood = Test.TestEqual(Label + TEXT(": MaxHP P2"), Actual.MaxHPP2, Expected.MaxHPP2);
    bGood &= Test.TestEqual(Label + TEXT(": AD P2"), Actual.ADP2, Expected.ADP2);
    bGood &= Test.TestEqual(Label + TEXT(": AP P2"), Actual.APP2, Expected.APP2);
    bGood &= Test.TestEqual(Label + TEXT(": resist P2"), Actual.ResistP2, Expected.ResistP2);
    bGood &= ExpectRational(Test, Label + TEXT(": attack speed"), Actual.AttackSpeed, Expected.AttackSpeed);
    bGood &= ExpectRational(Test, Label + TEXT(": move speed"), Actual.MoveSpeedCmPerSec, Expected.MoveSpeedCmPerSec);
    bGood &= ExpectRational(Test, Label + TEXT(": attack range"), Actual.AttackRangeCm, Expected.AttackRangeCm);
    bGood &= ExpectRational(Test, Label + TEXT(": HP regeneration"), Actual.HPRegenPerSec, Expected.HPRegenPerSec);
    bGood &= ExpectRational(Test, Label + TEXT(": momentum regeneration"), Actual.MomentumRegenPerSec, Expected.MomentumRegenPerSec);
    bGood &= Test.TestEqual(Label + TEXT(": crit chance bp"), Actual.CritChanceBp, Expected.CritChanceBp);
    bGood &= Test.TestEqual(Label + TEXT(": cooldown haste P2"), Actual.CooldownHasteP2, Expected.CooldownHasteP2);
    return bGood;
}

// Every row must explain its final exactly, match the typed final and stay inside the compiled bounds.
bool ExpectExplainedFinals(FAutomationTestBase& Test, const FString& Label, const FLDAttributeProjection& Projection,
    const FLDDemoContentSnapshot& Catalog)
{
    const TArray<FLDAttributeContributions>& Rows = Projection.Contributions;
    if (!Test.TestEqual(Label + TEXT(": one contribution row per attribute"), Rows.Num(), int32(EAttribute::Count)))
    {
        return false;
    }
    FString MathError;
    LDDemoContent::FCheck Check(MathError);
    LDDemoContent::FNumbers N(Check);
    bool bGood = true;
    for (int32 Index = 0; Index < Rows.Num(); ++Index)
    {
        const FLDAttributeContributions& Row = Rows[Index];
        const FString What = FString::Printf(TEXT("%s: contribution row %d"), *Label, Index);
        const LDDemoContent::FExact Flat = N.Add(N.Add(N.Add(N.Value(Row.LevelGrowth.Flat), N.Value(Row.PermanentChoices.Flat)),
            N.Value(Row.Cards.Flat)), N.Value(Row.Dev.Flat));
        const LDDemoContent::FExact Ratio = N.Add(N.Add(N.Add(N.Value(Row.LevelGrowth.AdditiveRatio),
            N.Value(Row.PermanentChoices.AdditiveRatio)), N.Value(Row.Cards.AdditiveRatio)), N.Value(Row.Dev.AdditiveRatio));
        // #112 §4: every attribute clamps to its catalog bounds; a clamped row reports it and its final differs from the sum.
        LDDemoContent::FExact Sum = N.Mul(N.Add(N.Value(Row.Base), Flat), N.Add(N.Value(1), Ratio));
        // Max HP then grows by the level amp, floored to a hundredth (STAT.MaxHP.LevelAmpPerLevel).
        const FLDDemoContentParameters& Tuning = Catalog.Get().Parameters;
        if (Row.Attribute == EAttribute::MaxHP && Tuning.MaxHP.PerLevelP2 > 0 && Tuning.MaxHPLevelAmpBp > 0)
        {
            const LDDemoContent::FExact Steps = N.Mul(N.Value(Row.LevelGrowth.Flat), N.Value(100, Tuning.MaxHP.PerLevelP2));
            const LDDemoContent::FExact Grown = N.Mul(N.Mul(Sum, N.Add(N.Value(1), N.Mul(Steps, N.Value(Tuning.MaxHPLevelAmpBp, 10000)))),
                N.Value(100));
            Sum = N.Value(Grown.N.ToInt() / Grown.D.ToInt(), 100);
        }
        const bool bExplained = N.EQ(Sum, N.Value(Row.Final));
        bGood &= Test.TestTrue(What + TEXT(" keeps attribute order"), Row.Attribute == static_cast<EAttribute>(Index));
        bGood &= Test.TestTrue(What + TEXT(" final is (base + flat) x (1 + ratio), or clamped and marked"),
            bExplained != Row.bClamped);
    }
    const FLDProjectedAttributes& Final = Projection.Final;
    const auto Explained = [&N, &Rows](EAttribute Attribute, int64 Stored, int64 Scale)
    {
        return N.EQ(N.Value(Rows[int32(Attribute)].Final), N.Value(Stored, Scale));
    };
    const auto Same = [&Rows](EAttribute Attribute, const FLDDemoRational& Typed)
    {
        const FLDDemoRational& Row = Rows[int32(Attribute)].Final;
        return Row.Numerator == Typed.Numerator && Row.Denominator == Typed.Denominator;
    };
    bGood &= Test.TestTrue(Label + TEXT(": typed finals equal the explained finals"),
        Explained(EAttribute::MaxHP, Final.MaxHPP2, 100)
        && Explained(EAttribute::AD, Final.ADP2, 100) && Explained(EAttribute::AP, Final.APP2, 100)
        && Explained(EAttribute::Resist, Final.ResistP2, 100)
        && Same(EAttribute::AttackSpeed, Final.AttackSpeed) && Same(EAttribute::MoveSpeed, Final.MoveSpeedCmPerSec)
        && Same(EAttribute::AttackRange, Final.AttackRangeCm) && Same(EAttribute::HPRegen, Final.HPRegenPerSec)
        && Same(EAttribute::MomentumRegen, Final.MomentumRegenPerSec) && Explained(EAttribute::CritChance, Final.CritChanceBp, 10000)
        && Explained(EAttribute::CooldownHaste, Final.CooldownHasteP2, 100));
    const FLDDemoContentParameters& P = Catalog.Get().Parameters;
    const auto InPoints = [](int64 Value, const FLDDemoP2Bounds& Bounds)
    {
        return Value >= Bounds.MinP2 && Value <= Bounds.MaxP2;
    };
    const auto InRange = [&N](const FLDDemoRational& Value, const FLDDemoRational& Low, const FLDDemoRational& High)
    {
        return N.LE(N.Value(Low), N.Value(Value)) && N.LE(N.Value(Value), N.Value(High));
    };
    bGood &= Test.TestTrue(Label + TEXT(": every final stays inside the compiled catalog bounds"),
        InPoints(Final.MaxHPP2, P.MaxHP) && InPoints(Final.ADP2, P.AD)
        && InPoints(Final.APP2, P.AP) && InPoints(Final.ResistP2, P.Resist)
        && InRange(Final.AttackSpeed, P.AttackSpeed.Min, P.AttackSpeed.Max)
        && InRange(Final.MoveSpeedCmPerSec, P.MoveSpeedCmPerSec.Min, P.MoveSpeedCmPerSec.Max)
        && InRange(Final.AttackRangeCm, P.AttackRangeCm.Min, P.AttackRangeCm.Max)
        && InRange(Final.HPRegenPerSec, P.HPRegen.Min, P.HPRegen.Max)
        && InRange(Final.MomentumRegenPerSec, MakeRational(0), MakeRational(P.Momentum.MaxP2, 100))
        && Final.CritChanceBp >= 0 && Final.CritChanceBp <= 10000
        && Final.CooldownHasteP2 >= 0 && Final.CooldownHasteP2 <= P.CooldownHasteMaxP2);
    bGood &= Test.TestTrue(Label + TEXT(": exact test arithmetic stays representable"), Check.Good);
    return bGood;
}

bool ProjectBuild(FAutomationTestBase& Test, const FString& Label, const FLDAttributeBuildValues& Build,
    const FLDDemoContentSnapshot& Catalog, FLDAttributeProjection& Out)
{
    const FLDAttributeProjectionResult Result = LDAttributeProjection::Project(Build, Catalog);
    if (!Test.TestTrue(Label + TEXT(": projection succeeds"), Result.IsSuccess()))
    {
        Test.AddError(Label + TEXT(": ") + Result.Error.Field + TEXT(": ") + Result.Error.Message);
        return false;
    }
    Out = Result.Value.GetValue();
    bool bGood = Test.TestTrue(Label + TEXT(": success carries no error"),
        Result.Error.Code == EError::None && Result.Error.Field.IsEmpty() && Result.Error.Message.IsEmpty());
    bGood &= ExpectExplainedFinals(Test, Label, Out, Catalog);
    return bGood;
}

template <typename TResult>
bool ExpectRefusal(FAutomationTestBase& Test, const FString& Label, const TResult& Result, EError Code,
    const TCHAR* Field)
{
    const bool bGood = Test.TestTrue(Label + TEXT(": typed refusal without a success-shaped value"),
        !Result.IsSuccess() && !Result.Value.IsSet() && Result.Error.Code == Code
        && !Result.Error.Message.IsEmpty() && Result.Error.Field.Equals(Field, ESearchCase::CaseSensitive));
    if (!bGood)
    {
        Test.AddInfo(FString::Printf(TEXT("%s: code %d, field '%s', message '%s'"), *Label,
            int32(Result.Error.Code), *Result.Error.Field, *Result.Error.Message));
    }
    return bGood;
}

bool ExpectBasicTiming(FAutomationTestBase& Test, const FString& Label, const FLDDemoContentSnapshot& Catalog,
    const FLDDemoRational& AttackSpeed, int64 IntervalMs, int64 WindupMs)
{
    FLDBasicTimingInput Input;
    Input.BaseAttackSpeed = Catalog.Get().Parameters.AttackSpeed.Base;
    Input.CurrentAttackSpeed = AttackSpeed;
    Input.BaseWindupMs = Catalog.Get().Parameters.BasicAttackWindupMs;
    const FLDBasicTimingResult Result = LDTactical::EvaluateBasicTiming(Input, Catalog);
    if (!Test.TestTrue(Label + TEXT(": projected attack speed feeds the basic timing evaluator"), Result.IsSuccess()))
    {
        Test.AddError(Result.Error.Field + TEXT(": ") + Result.Error.Message);
        return false;
    }
    bool bGood = Test.TestEqual(Label + TEXT(": interval ms"), Result.Value->IntervalMs, IntervalMs);
    bGood &= Test.TestEqual(Label + TEXT(": windup ms"), Result.Value->WindupMs, WindupMs);
    return bGood;
}

bool SameRational(const FLDDemoRational& A, const FLDDemoRational& B)
{
    return A.Numerator == B.Numerator && A.Denominator == B.Denominator;
}

bool SameTerms(const FLDAttributeTerms& A, const FLDAttributeTerms& B)
{
    return SameRational(A.Flat, B.Flat) && SameRational(A.AdditiveRatio, B.AdditiveRatio);
}

// Attributes and explanations are source-order independent.
bool SameAttributes(const FLDAttributeProjection& A, const FLDAttributeProjection& B)
{
    const FLDProjectedAttributes& L = A.Final;
    const FLDProjectedAttributes& R = B.Final;
    bool bSame = L.MaxHPP2 == R.MaxHPP2 && L.ADP2 == R.ADP2 && L.APP2 == R.APP2
        && L.ResistP2 == R.ResistP2 && SameRational(L.AttackSpeed, R.AttackSpeed)
        && SameRational(L.MoveSpeedCmPerSec, R.MoveSpeedCmPerSec) && SameRational(L.AttackRangeCm, R.AttackRangeCm)
        && SameRational(L.HPRegenPerSec, R.HPRegenPerSec) && SameRational(L.MomentumRegenPerSec, R.MomentumRegenPerSec)
        && L.CritChanceBp == R.CritChanceBp && L.CooldownHasteP2 == R.CooldownHasteP2
        && A.Milestones == B.Milestones
        && A.Contributions.Num() == B.Contributions.Num();
    for (int32 Index = 0; bSame && Index < A.Contributions.Num(); ++Index)
    {
        const FLDAttributeContributions& X = A.Contributions[Index];
        const FLDAttributeContributions& Y = B.Contributions[Index];
        bSame = X.Attribute == Y.Attribute && SameRational(X.Base, Y.Base) && SameTerms(X.LevelGrowth, Y.LevelGrowth)
            && SameTerms(X.PermanentChoices, Y.PermanentChoices) && SameTerms(X.Dev, Y.Dev)
            && SameRational(X.Final, Y.Final) && X.bClamped == Y.bClamped;
    }
    return bSame;
}

FLDResourceMaxChangeInput ResourceInput(ELDResourcePool Pool, int64 OldCurrentP2, int64 OldMaxP2, int64 NewMaxP2)
{
    FLDResourceMaxChangeInput Input;
    Input.Pool = Pool;
    Input.OldCurrentP2 = OldCurrentP2;
    Input.OldMaxP2 = OldMaxP2;
    Input.NewMaxP2 = NewMaxP2;
    return Input;
}

bool ExpectResource(FAutomationTestBase& Test, const FString& Label, const FLDDemoContentSnapshot& Catalog,
    ELDResourcePool Pool, int64 OldCurrentP2, int64 OldMaxP2, int64 NewMaxP2, int64 ExpectedP2)
{
    const FLDResourceMaxChangeResult Result = LDAttributeProjection::ResourceMaxChange(
        ResourceInput(Pool, OldCurrentP2, OldMaxP2, NewMaxP2), Catalog);
    if (!Test.TestTrue(Label + TEXT(": conversion succeeds"), Result.IsSuccess()))
    {
        Test.AddError(Label + TEXT(": ") + Result.Error.Field + TEXT(": ") + Result.Error.Message);
        return false;
    }
    bool bGood = Test.TestEqual(Label + TEXT(": new current P2"), Result.Value->NewCurrentP2, ExpectedP2);
    bGood &= Test.TestTrue(Label + TEXT(": success carries no error"),
        Result.Error.Code == EError::None && Result.Error.Field.IsEmpty() && Result.Error.Message.IsEmpty());
    return bGood;
}

bool RunApprovedLevels(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    FLDAttributeProjection Projection;
    if (!ProjectBuild(Test, TEXT("Level 1 character"), MakeBuild(1), *Catalog, Projection)
        || !ExpectAttributes(Test, TEXT("Level 1 character"), Projection.Final, ApprovedLevel(1)))
    {
        return false;
    }
    const TArray<FLDAttributeContributions>& Rows = Projection.Contributions;
    bool bGood = ExpectRational(Test, TEXT("Level 1 AD base"), Rows[int32(EAttribute::AD)].Base, MakeRational(70));
    bGood &= ExpectTerms(Test, TEXT("Level 1 has no AD growth"), Rows[int32(EAttribute::AD)].LevelGrowth,
        MakeRational(0), MakeRational(0));
    bGood &= ExpectBasicTiming(Test, TEXT("Level 1 attack speed"), *Catalog, Projection.Final.AttackSpeed, 1177, 180);

    if (!ProjectBuild(Test, TEXT("Level 2 character"), MakeBuild(2), *Catalog, Projection))
    {
        return false;
    }
    bGood &= Test.TestEqual(TEXT("Level 2 maximum HP is 985 x 1.07"), Projection.Final.MaxHPP2, int64(105395));
    for (const int32 Level : {4, 5, 6})
    {
        const FString Label = FString::Printf(TEXT("Level %d character"), Level);
        if (!ProjectBuild(Test, Label, MakeBuild(uint8(Level)), *Catalog, Projection))
        {
            return false;
        }
        bGood &= ExpectAttributes(Test, Label, Projection.Final, ApprovedLevel(Level));
    }

    if (!ProjectBuild(Test, TEXT("Level 10 character"), MakeBuild(10), *Catalog, Projection)
        || !ExpectAttributes(Test, TEXT("Level 10 character"), Projection.Final, ApprovedLevel(10)))
    {
        return false;
    }
    bGood &= ExpectRational(Test, TEXT("Level 10 maximum HP base"), Rows[int32(EAttribute::MaxHP)].Base, MakeRational(860));
    bGood &= ExpectTerms(Test, TEXT("Level 10 maximum HP growth"), Rows[int32(EAttribute::MaxHP)].LevelGrowth,
        MakeRational(1125), MakeRational(0));
    bGood &= ExpectTerms(Test, TEXT("Level 10 AD growth"), Rows[int32(EAttribute::AD)].LevelGrowth,
        MakeRational(144, 5), MakeRational(0));
    bGood &= ExpectRational(Test, TEXT("Level 10 AD final"), Rows[int32(EAttribute::AD)].Final, MakeRational(494, 5));
    bGood &= ExpectTerms(Test, TEXT("Level 10 attack-speed growth is one additive ratio"),
        Rows[int32(EAttribute::AttackSpeed)].LevelGrowth, MakeRational(0), MakeRational(9, 50));
    bGood &= ExpectTerms(Test, TEXT("Level 10 HP regeneration growth"), Rows[int32(EAttribute::HPRegen)].LevelGrowth,
        MakeRational(27, 25), MakeRational(0));
    for (const EAttribute Flat : {EAttribute::MomentumRegen, EAttribute::MoveSpeed, EAttribute::AttackRange, EAttribute::CritChance, EAttribute::CooldownHaste})
    {
        bGood &= ExpectTerms(Test, TEXT("Attributes without a level key do not grow"), Rows[int32(Flat)].LevelGrowth,
            MakeRational(0), MakeRational(0));
    }
    bGood &= ExpectBasicTiming(Test, TEXT("Level 10 attack speed"), *Catalog, Projection.Final.AttackSpeed, 998, 153);
    return bGood;
}

bool RunStatPoints(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    FLDAttributeProjection Projection;
    bool bGood = true;
    // #198: ten points into each stat at level 10 (base AD 98.8, max HP 1985 x 1.63 level amp, MP regeneration 1.92, resistances 27,
    // attack speed 0.75 x 1.18, HP regeneration 2.68); each point adds its stat's PerPoint bonuses once, never compounding.
    struct FStatCase
    {
        const TCHAR* Id;
        TFunction<void(FExpectedAttributes&)> Expect;
        EAttribute Attribute;
        FLDDemoRational ChoiceFlat;
        FLDDemoRational ChoiceRatio;
    };
    const FLDDemoRational Zero = MakeRational(0);
    const TArray<FStatCase> Stats = {
        {TEXT("stat_physique"), [](FExpectedAttributes& E) { E.MaxHPP2 = 427875; E.HPRegenPerSec = MakeRational(82, 25); },
            EAttribute::MaxHP, MakeRational(640), Zero},
        {TEXT("stat_thick_skin"), [](FExpectedAttributes& E) { E.ResistP2 = 5700; },
            EAttribute::Resist, MakeRational(30), Zero},
        {TEXT("stat_strength"), [](FExpectedAttributes& E) { E.ADP2 = 13480; E.CritChanceBp = 650; },
            EAttribute::AD, MakeRational(36), Zero},
        {TEXT("stat_brains"), [](FExpectedAttributes& E) { E.APP2 = 6000; E.CooldownHasteP2 = 1000; E.MomentumRegenPerSec = MakeRational(31, 5); },
            EAttribute::AP, MakeRational(60), Zero},
        {TEXT("stat_agility"), [](FExpectedAttributes& E) { E.AttackSpeed = MakeRational(2771, 2000); E.MoveSpeedCmPerSec = MakeRational(1272, 5); },
            EAttribute::AttackSpeed, Zero, MakeRational(9, 20)},
    };
    if (!Test.TestEqual(TEXT("The approved catalog holds the five point-bought stats"), Catalog->Get().Stats.Num(), Stats.Num()))
    {
        return false;
    }
    for (const FStatCase& Case : Stats)
    {
        const FString Label = FString::Printf(TEXT("Ten %s points at level 10"), Case.Id);
        FExpectedAttributes Stacked = ApprovedLevel(10);
        Case.Expect(Stacked);
        if (!ProjectBuild(Test, Label, MakeBuild(10, {FLDStatPointsValue(Case.Id, 10)}), *Catalog, Projection))
        {
            return false;
        }
        bGood &= ExpectAttributes(Test, Label + TEXT(" add every per-point bonus"), Projection.Final, Stacked);
        const FLDAttributeContributions& Row = Projection.Contributions[int32(Case.Attribute)];
        bGood &= ExpectTerms(Test, Label + TEXT(" permanent-choice terms"), Row.PermanentChoices, Case.ChoiceFlat, Case.ChoiceRatio);
        bGood &= ExpectTerms(Test, Label + TEXT(" leave the DEV row empty"), Row.Dev, Zero, Zero);
        for (int32 Index = 0; Index < Projection.Contributions.Num(); ++Index)
        {
            bGood &= Test.TestFalse(FString::Printf(TEXT("%s: row %d is inside its bound"), *Label, Index),
                Projection.Contributions[Index].bClamped);
        }
    }
    bGood &= ExpectTerms(Test, TEXT("Ten agility points add one move-speed ratio"),
        Projection.Contributions[int32(EAttribute::MoveSpeed)].PermanentChoices, Zero, MakeRational(3, 50));

    // Points of several stats at level 6 (max HP (1485 + 192) x 1.35, AD 87, attack speed 0.75 x 1.1, HP regeneration 2.2).
    FExpectedAttributes Mixed = ApprovedLevel(6);
    Mixed.MaxHPP2 = 226395;
    Mixed.HPRegenPerSec = MakeRational(119, 50);
    Mixed.ADP2 = 9320;
    Mixed.CritChanceBp = 130;
    Mixed.AttackSpeed = MakeRational(3893, 4000);
    Mixed.MoveSpeedCmPerSec = MakeRational(6036, 25);
    FLDAttributeProjection Reversed;
    if (!ProjectBuild(Test, TEXT("Level 6 mixed points"), MakeBuild(6, {FLDStatPointsValue(TEXT("stat_physique"), 3),
            FLDStatPointsValue(TEXT("stat_strength"), 2), FLDStatPointsValue(TEXT("stat_agility"), 1)}), *Catalog, Projection)
        || !ProjectBuild(Test, TEXT("The same points listed in reverse"), MakeBuild(6, {FLDStatPointsValue(TEXT("stat_agility"), 1),
            FLDStatPointsValue(TEXT("stat_strength"), 2), FLDStatPointsValue(TEXT("stat_physique"), 3)}), *Catalog, Reversed))
    {
        return false;
    }
    bGood &= ExpectAttributes(Test, TEXT("Level 6 mixed points"), Projection.Final, Mixed);
    bGood &= Test.TestTrue(TEXT("Point order changes neither attributes nor explanations"), SameAttributes(Projection, Reversed));
    bGood &= ExpectTerms(Test, TEXT("Mixed AD permanent choices"), Projection.Contributions[int32(EAttribute::AD)].PermanentChoices,
        MakeRational(36, 5), Zero);
    bGood &= ExpectTerms(Test, TEXT("Mixed attack-speed growth stays its own term"),
        Projection.Contributions[int32(EAttribute::AttackSpeed)].LevelGrowth, Zero, MakeRational(1, 10));
    bGood &= ExpectTerms(Test, TEXT("Mixed attack-speed points"), Projection.Contributions[int32(EAttribute::AttackSpeed)].PermanentChoices,
        Zero, MakeRational(9, 200));
    FLDAttributeProjection Plain;
    if (!ProjectBuild(Test, TEXT("Level 6 without points"), MakeBuild(6), *Catalog, Plain))
    {
        return false;
    }
    bGood &= ExpectAttributes(Test, TEXT("No allocated point adds nothing"), Plain.Final, ApprovedLevel(6));
    for (const FLDAttributeContributions& Row : Plain.Contributions)
    {
        bGood &= ExpectTerms(Test, TEXT("An empty allocation has no permanent-choice term"), Row.PermanentChoices, Zero, Zero);
    }
    return bGood;
}

// Each installed copy of a card adds one point of its card's stat to the Cards term (never to the allocated choices).
bool RunCardStatPoints(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    const auto Card = [](const TCHAR* Id, uint16 Serial)
    {
        FLDInstalledCardValue Row;
        Row.CardId = FName(Id);
        Row.Serial = Serial;
        Row.TargetKind = ELDCardTargetKind::Body;
        return Row;
    };
    FLDAttributeProjection Plain, One, Two, Mixed;
    FLDAttributeBuildValues OneCard = MakeBuild(10);
    OneCard.Cards = {Card(TEXT("card_hang_on"), 1)};
    FLDAttributeBuildValues TwoCards = MakeBuild(10);
    TwoCards.Cards = {Card(TEXT("card_hang_on"), 1), Card(TEXT("card_hang_on"), 2)};
    FLDAttributeBuildValues WithPoints = MakeBuild(10, {FLDStatPointsValue(TEXT("stat_strength"), 2)});
    WithPoints.Cards = {Card(TEXT("card_third_breath"), 3)};
    if (!ProjectBuild(Test, TEXT("Level 10 without cards"), MakeBuild(10), *Catalog, Plain)
        || !ProjectBuild(Test, TEXT("One physique card"), OneCard, *Catalog, One)
        || !ProjectBuild(Test, TEXT("Two physique copies"), TwoCards, *Catalog, Two)
        || !ProjectBuild(Test, TEXT("Two strength points and a strength card"), WithPoints, *Catalog, Mixed))
    {
        return false;
    }
    const FLDDemoRational Zero = MakeRational(0);
    bool bGood = Test.TestEqual(TEXT("A physique card adds one physique point of max HP (x1.63 at level 10)"), One.Final.MaxHPP2, Plain.Final.MaxHPP2 + 10432);
    bGood &= ExpectTerms(Test, TEXT("The card point sits in the Cards term"), One.Contributions[int32(EAttribute::MaxHP)].Cards,
        MakeRational(64), Zero);
    bGood &= ExpectTerms(Test, TEXT("A card point is no allocated choice"), One.Contributions[int32(EAttribute::MaxHP)].PermanentChoices,
        Zero, Zero);
    bGood &= Test.TestEqual(TEXT("Each installed copy adds its own point"), Two.Final.MaxHPP2, Plain.Final.MaxHPP2 + 20864);
    bGood &= Test.TestEqual(TEXT("Card and allocated points add alike"), Mixed.Final.ADP2, Plain.Final.ADP2 + 3 * 360);
    bGood &= Test.TestEqual(TEXT("A strength card adds its crit share too"), Mixed.Final.CritChanceBp, Plain.Final.CritChanceBp + 3 * 65);
    return bGood;
}

// Milestone tiers follow the projected points (allocated plus one per installed card of the stat): reaching a threshold
// opens its tier, a respec or an uninstall that falls below it loses the tier, and every stat counts on its own.
bool RunMilestoneTiers(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoMilestoneParameters& M = Catalog->Get().Parameters.Milestone;
    const int32 T1 = int32(M.Tier1Points), T2 = int32(M.Tier2Points), T3 = int32(M.Tier3Points);
    bool bGood = Test.TestTrue(TEXT("Fixture tiers ascend"), T1 > 1 && T1 < T2 && T2 < T3);
    const auto Card = [](const TCHAR* Id, uint16 Serial)
    {
        FLDInstalledCardValue Row;
        Row.CardId = FName(Id);
        Row.Serial = Serial;
        Row.TargetKind = ELDCardTargetKind::Body;
        return Row;
    };
    FLDAttributeProjection Below, Allocated, WithCard, Uninstalled, Respecced, Mixed;
    FLDAttributeBuildValues CardBuild = MakeBuild(16, {FLDStatPointsValue(TEXT("stat_physique"), T1 - 1)});
    CardBuild.Cards = {Card(TEXT("card_hang_on"), 1)};
    FLDAttributeBuildValues MixedBuild = MakeBuild(16, {FLDStatPointsValue(TEXT("stat_strength"), T3),
        FLDStatPointsValue(TEXT("stat_brains"), T2 - 1)});
    MixedBuild.Cards = {Card(TEXT("card_third_breath"), 1)};
    if (!ProjectBuild(Test, TEXT("One point below the first tier"), MakeBuild(16, {FLDStatPointsValue(TEXT("stat_physique"), T1 - 1)}), *Catalog, Below)
        || !ProjectBuild(Test, TEXT("Allocated points reach the first tier"), MakeBuild(16, {FLDStatPointsValue(TEXT("stat_physique"), T1)}), *Catalog, Allocated)
        || !ProjectBuild(Test, TEXT("A card point completes the first tier"), CardBuild, *Catalog, WithCard)
        || !ProjectBuild(Test, TEXT("The card uninstalled"), MakeBuild(16, {FLDStatPointsValue(TEXT("stat_physique"), T1 - 1)}), *Catalog, Uninstalled)
        || !ProjectBuild(Test, TEXT("A respec below the threshold"), MakeBuild(16, {FLDStatPointsValue(TEXT("stat_physique"), 2)}), *Catalog, Respecced)
        || !ProjectBuild(Test, TEXT("Top strength with a strength card, brains one short"), MixedBuild, *Catalog, Mixed))
    {
        return false;
    }
    bGood &= Test.TestEqual(TEXT("One point short holds no tier"), Below.Milestones.Of(ELDMilestoneStat::Physique), 0);
    bGood &= Test.TestEqual(TEXT("The threshold opens the first tier"), Allocated.Milestones.Of(ELDMilestoneStat::Physique), 1);
    bGood &= Test.TestEqual(TEXT("An installed card's point counts toward the tier"), WithCard.Milestones.Of(ELDMilestoneStat::Physique), 1);
    bGood &= Test.TestEqual(TEXT("The projected points carry the card point"), WithCard.StatPoints.Of(ELDMilestoneStat::Physique), T1);
    bGood &= Test.TestEqual(TEXT("Uninstalling the card loses the tier"), Uninstalled.Milestones.Of(ELDMilestoneStat::Physique), 0);
    bGood &= Test.TestEqual(TEXT("A respec below the threshold loses the tier"), Respecced.Milestones.Of(ELDMilestoneStat::Physique), 0);
    bGood &= Test.TestEqual(TEXT("Points past the top threshold stay at the top tier"), Mixed.Milestones.Of(ELDMilestoneStat::Strength), 3);
    bGood &= Test.TestEqual(TEXT("Each stat counts its own points"), Mixed.Milestones.Of(ELDMilestoneStat::Brains), 1);
    bGood &= Test.TestTrue(TEXT("Other stats hold nothing"), Mixed.Milestones.Of(ELDMilestoneStat::Agility) == 0
        && Mixed.Milestones.Of(ELDMilestoneStat::Physique) == 0 && Mixed.Milestones.Of(ELDMilestoneStat::ThickSkin) == 0);
    bGood &= Test.TestEqual(TEXT("Only top tiers reach the public mask"), int32(Mixed.Milestones.TopMask()),
        int32(1u << uint32(ELDMilestoneStat::Strength)));
    bGood &= Test.TestTrue(TEXT("Thresholds map to tiers"), LDMilestones::TierFor(M, T2 - 1) == 1 && LDMilestones::TierFor(M, T2) == 2
        && LDMilestones::TierFor(M, T3) == 3 && LDMilestones::TierFor(M, 0) == 0);
    return bGood;
}

bool RunEnvelope(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    FLDAttributeProjection Projection;
    const auto Envelope = [&Test, &Catalog, &Projection](const TCHAR* Label, const TCHAR* Stat, int32 Points)
    {
        return ProjectBuild(Test, Label, MakeBuild(16, {FLDStatPointsValue(Stat, Points)}), *Catalog, Projection);
    };
    // Level 16 holds 3 + 15 x 3 = 48 points; every stat stays inside its bound with all of them except max HP (base 2060, AD 118,
    // resistances 48, HP regeneration 3.4, momentum regeneration 5, attack speed 0.75 x 1.3).
    if (!Envelope(TEXT("Physique envelope"), TEXT("stat_physique"), 48)) { return false; }
    bool bGood = Test.TestEqual(TEXT("HP envelope is (2735 + 48 x 64) x 2.05, under the 20000 maximum"), Projection.Final.MaxHPP2, int64(1190435));
    bGood &= ExpectRational(Test, TEXT("HP regeneration envelope is 3.4 + 48 x 0.06"), Projection.Final.HPRegenPerSec, MakeRational(157, 25));
    if (!Envelope(TEXT("Thick skin envelope"), TEXT("stat_thick_skin"), 48)) { return false; }
    bGood &= Test.TestTrue(TEXT("Resistance envelope is 33 + 48 x 3"), Projection.Final.ResistP2 == 17700);
    if (!Envelope(TEXT("Strength envelope"), TEXT("stat_strength"), 48)) { return false; }
    bGood &= Test.TestTrue(TEXT("AD envelope is 118 + 48 x 3.6 with 48 x 0.65% crit"),
        Projection.Final.ADP2 == 29080 && Projection.Final.CritChanceBp == 3120);
    if (!Envelope(TEXT("Brains envelope"), TEXT("stat_brains"), 48)) { return false; }
    bGood &= Test.TestTrue(TEXT("AP envelope is 48 x 6 with 48 haste"), Projection.Final.APP2 == 28800 && Projection.Final.CooldownHasteP2 == 4800);
    bGood &= ExpectRational(Test, TEXT("Momentum regeneration envelope is 5 + 48 x 0.12"), Projection.Final.MomentumRegenPerSec, MakeRational(269, 25));
    if (!Envelope(TEXT("Agility envelope"), TEXT("stat_agility"), 48)) { return false; }
    bGood &= ExpectRational(Test, TEXT("Attack-speed envelope is 0.85 x 3.46"), Projection.Final.AttackSpeed, MakeRational(2941, 1000));
    bGood &= ExpectRational(Test, TEXT("Move-speed envelope is 240 x 1.288"), Projection.Final.MoveSpeedCmPerSec, MakeRational(7728, 25));
    bGood &= ExpectBasicTiming(Test, TEXT("Attack-speed envelope"), *Catalog, Projection.Final.AttackSpeed, 341, 53);

    // Past level 16 XP keeps adding points; with the raised caps 78 points of one stat still stay inside its bound.
    if (!Envelope(TEXT("Brains past level 16"), TEXT("stat_brains"), 78)) { return false; }
    bGood &= Test.TestTrue(TEXT("78 brains: AP 468, 78 haste and 5 + 78 x 0.12 momentum/s, none clamped"), Projection.Final.APP2 == 46800
        && Projection.Final.CooldownHasteP2 == 7800
        && Projection.Final.MomentumRegenPerSec.Numerator * 25 == 359 * Projection.Final.MomentumRegenPerSec.Denominator
        && !Projection.Contributions[int32(EAttribute::AP)].bClamped
        && !Projection.Contributions[int32(EAttribute::CooldownHaste)].bClamped
        && !Projection.Contributions[int32(EAttribute::MomentumRegen)].bClamped);
    if (!Envelope(TEXT("Physique past level 16"), TEXT("stat_physique"), 78)) { return false; }
    bGood &= Test.TestTrue(TEXT("78 physique: max HP (2735 + 78 x 64) x 2.05 under the 20000 maximum"), Projection.Final.MaxHPP2 == 1584035
        && !Projection.Contributions[int32(EAttribute::MaxHP)].bClamped);
    return bGood;
}

bool RunRefusals(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    const auto Refused = [&Test, &Catalog](const TCHAR* Label, const FLDAttributeBuildValues& Build, EError Code,
        const TCHAR* Field)
    {
        return ExpectRefusal(Test, Label, LDAttributeProjection::Project(Build, *Catalog), Code, Field);
    };
    const auto Points = [](const TCHAR* Id, int32 Count) { return FLDStatPointsValue(Id, Count); };
    bool bGood = Refused(TEXT("Level zero"), MakeBuild(0), EError::InputDomain, TEXT("Level"));
    bGood &= Refused(TEXT("Level seventeen"), MakeBuild(17), EError::InputDomain, TEXT("Level"));
    bGood &= Refused(TEXT("Level 255"), MakeBuild(255), EError::InputDomain, TEXT("Level"));
    bGood &= Refused(TEXT("Unknown stat"), MakeBuild(10, {Points(TEXT("stat_missing"), 1)}), EError::UnknownDefinition,
        TEXT("StatPoints[0]"));
    bGood &= Refused(TEXT("An active is no stat"), MakeBuild(10, {Points(TEXT("craft_q_directional"), 1)}), EError::UnknownDefinition,
        TEXT("StatPoints[0]"));
    bGood &= Refused(TEXT("A stat listed twice"), MakeBuild(10, {Points(TEXT("stat_strength"), 1), Points(TEXT("stat_strength"), 2)}),
        EError::DuplicateSource, TEXT("StatPoints[1]"));
    bGood &= Refused(TEXT("Case-folded ids cannot list one stat twice"),
        MakeBuild(10, {Points(TEXT("stat_strength"), 1), Points(TEXT("Stat_Strength"), 1)}), EError::DuplicateSource, TEXT("StatPoints[1]"));
    bGood &= Refused(TEXT("A stat row of no point"), MakeBuild(10, {Points(TEXT("stat_strength"), 0)}), EError::InputDomain,
        TEXT("StatPoints[0]"));
    bGood &= Refused(TEXT("A negative stat row"), MakeBuild(10, {Points(TEXT("stat_physique"), 2), Points(TEXT("stat_strength"), -1)}),
        EError::InputDomain, TEXT("StatPoints[1]"));
    FLDAttributeProjection Projection;
    bGood &= ProjectBuild(Test, TEXT("Every stat once"), MakeBuild(16, {Points(TEXT("stat_physique"), 10), Points(TEXT("stat_thick_skin"), 10),
        Points(TEXT("stat_strength"), 10), Points(TEXT("stat_brains"), 9), Points(TEXT("stat_agility"), 9)}), *Catalog, Projection);
    bGood &= ProjectBuild(Test, TEXT("A case-folded stat id names the same stat"), MakeBuild(2, {Points(TEXT("Stat_Strength"), 1)}),
        *Catalog, Projection);
    bGood &= Test.TestEqual(TEXT("The case-folded stat projects like its canonical id"), Projection.Final.ADP2,
        ApprovedLevel(2).ADP2 + 360);
    return bGood;
}

bool RunResourceMaxChange(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    const auto Change = [&Catalog](const FLDResourceMaxChangeInput& Input)
    {
        return LDAttributeProjection::ResourceMaxChange(Input, *Catalog);
    };
    bool bGood = true;
    for (const ELDResourcePool Pool : {ELDResourcePool::HP})
    {
        const FString Name = TEXT("HP");
        // CONTENT_AND_BALANCE section 10.3: 40/100 -> 150 -> 30 -> 150 -> 100 returns to 40.
        bGood &= ExpectResource(Test, Name + TEXT(" 40/100 to max 150"), *Catalog, Pool, 4000, 10000, 15000, 6000);
        bGood &= ExpectResource(Test, Name + TEXT(" 60/150 to max 30"), *Catalog, Pool, 6000, 15000, 3000, 1200);
        bGood &= ExpectResource(Test, Name + TEXT(" 12/30 to max 150"), *Catalog, Pool, 1200, 3000, 15000, 6000);
        bGood &= ExpectResource(Test, Name + TEXT(" 60/150 back to max 100"), *Catalog, Pool, 6000, 15000, 10000, 4000);
        bGood &= ExpectResource(Test, Name + TEXT(" unchanged maximum"), *Catalog, Pool, 1234, 10000, 10000, 1234);
        bGood &= ExpectResource(Test, Name + TEXT(" full resource grows to the new maximum"), *Catalog, Pool, 62000, 62000, 67800, 67800);
        bGood &= ExpectResource(Test, Name + TEXT(" full resource shrinks to the new maximum"), *Catalog, Pool, 10000, 10000, 3000, 3000);
        bGood &= ExpectResource(Test, Name + TEXT(" zero current survives a shrink"), *Catalog, Pool, 0, 10000, 5000, 0);
        bGood &= ExpectResource(Test, Name + TEXT(" 0.02 of 100 halves to 0.01"), *Catalog, Pool, 2, 10000, 5000, 1);
        bGood &= ExpectResource(Test, Name + TEXT(" zero maximum, zero current and zero new maximum stay zero"),
            *Catalog, Pool, 0, 0, 0, 0);
        bGood &= ExpectRefusal(Test, Name + TEXT(" zero old maximum has no ratio for a positive new maximum"),
            Change(ResourceInput(Pool, 0, 0, 28000)), EError::NumericDomain, TEXT("OldMaxP2"));
        bGood &= ExpectRefusal(Test, Name + TEXT(" current above the old maximum"),
            Change(ResourceInput(Pool, 10001, 10000, 20000)), EError::InputDomain, TEXT("OldCurrentP2"));
        for (const FLDResourceMaxChangeInput& Negative : {ResourceInput(Pool, -1, 10000, 10000),
            ResourceInput(Pool, 0, -1, 10000), ResourceInput(Pool, 0, 10000, -1)})
        {
            bGood &= ExpectRefusal(Test, Name + TEXT(" negative P2 value"), Change(Negative), EError::InputDomain, TEXT("Resources"));
        }
        FLDResourceMaxChangeInput Missing = ResourceInput(Pool, 4000, 10000, 15000);
        Missing.OldCurrentP2.Reset();
        bGood &= ExpectRefusal(Test, Name + TEXT(" missing current"), Change(Missing), EError::MissingValue, TEXT("OldCurrentP2"));
        Missing = ResourceInput(Pool, 4000, 10000, 15000);
        Missing.OldMaxP2.Reset();
        bGood &= ExpectRefusal(Test, Name + TEXT(" missing old maximum"), Change(Missing), EError::MissingValue, TEXT("OldMaxP2"));
        Missing = ResourceInput(Pool, 4000, 10000, 15000);
        Missing.NewMaxP2.Reset();
        bGood &= ExpectRefusal(Test, Name + TEXT(" missing new maximum"), Change(Missing), EError::MissingValue, TEXT("NewMaxP2"));
    }
    bGood &= ExpectRefusal(Test, TEXT("Unset pool"), Change(FLDResourceMaxChangeInput()), EError::MissingValue, TEXT("Pool"));
    for (const uint8 Unknown : {uint8(2), uint8(3), uint8(255)})
    {
        bGood &= ExpectRefusal(Test, TEXT("Unknown pool"), Change(ResourceInput(static_cast<ELDResourcePool>(Unknown), 4000, 10000, 15000)),
            EError::InputDomain, TEXT("Pool"));
    }

    // HP refuses a positive value quantized to zero.
    bGood &= ExpectRefusal(Test, TEXT("HP 0.01/100 to max 50 underflows"),
        Change(ResourceInput(ELDResourcePool::HP, 1, 10000, 5000)), EError::NumericUnderflow, TEXT("NewMaxP2"));
    bGood &= ExpectRefusal(Test, TEXT("HP 0.01/800 to max 620 underflows"),
        Change(ResourceInput(ELDResourcePool::HP, 1, 80000, 62000)), EError::NumericUnderflow, TEXT("NewMaxP2"));
    bGood &= ExpectRefusal(Test, TEXT("Positive HP to a zero maximum underflows"),
        Change(ResourceInput(ELDResourcePool::HP, 5000, 10000, 0)), EError::NumericUnderflow, TEXT("NewMaxP2"));
    bGood &= ExpectResource(Test, TEXT("Zero HP to a zero maximum is not an underflow"), *Catalog, ELDResourcePool::HP, 0, 10000, 0, 0);

    FLDAttributeProjection LevelOne;
    FLDAttributeProjection LevelTwo;
    if (!ProjectBuild(Test, TEXT("Level 1 maximum HP"), MakeBuild(1), *Catalog, LevelOne)
        || !ProjectBuild(Test, TEXT("Level 2 maximum HP"), MakeBuild(2), *Catalog, LevelTwo))
    {
        return false;
    }
    bGood &= ExpectResource(Test, TEXT("Low-camp 583.94/860 HP after levelling becomes 715.63/1053.95"), *Catalog,
        ELDResourcePool::HP, 58394, LevelOne.Final.MaxHPP2, LevelTwo.Final.MaxHPP2, 71563);

    // Native fast path and exact wide-product path, on both sides of the int64 product boundary.
    bGood &= ExpectResource(Test, TEXT("Largest native product floors exactly"), *Catalog, ELDResourcePool::HP,
        3037000499LL, 3037000500LL, 3037000499LL, 3037000498LL);
    bGood &= ExpectResource(Test, TEXT("First wide product floors exactly"), *Catalog, ELDResourcePool::HP,
        3037000500LL, 3037000501LL, 3037000500LL, 3037000499LL);
    bGood &= ExpectResource(Test, TEXT("Wide product with an exact quotient"), *Catalog, ELDResourcePool::HP,
        3000000000000LL, 4000000000000LL, 5000000000000LL, 3750000000000LL);
    bGood &= ExpectResource(Test, TEXT("Products near int64 max floor without rounding"), *Catalog, ELDResourcePool::HP,
        MAX_int64 - 1, MAX_int64, MAX_int64 - 2, MAX_int64 - 3);

    struct FMaximumPair { int64 From; int64 To; };
    const FMaximumPair Pairs[] = {{62000, 80000}, {80000, 62000}, {10000, 15000}, {15000, 3000}, {28000, 40000},
        {114200, 240200}, {240200, 114200}};
    for (const ELDResourcePool Pool : {ELDResourcePool::HP})
    {
        for (const FMaximumPair& Pair : Pairs)
        {
            const FString Label = FString::Printf(TEXT("%s round trip %lld -> %lld -> %lld"),
                TEXT("HP"), Pair.From, Pair.To, Pair.From);
            TArray<int64> Samples;
            for (int64 Value = 0; Value < FMath::Min<int64>(2000, Pair.From); ++Value)
            {
                Samples.Add(Value);
            }
            for (int64 Value = 2000; Value < Pair.From; Value += 997)
            {
                Samples.Add(Value);
            }
            Samples.Add(Pair.From);
            int64 Violations = 0;
            int64 Underflows = 0;
            FString FirstViolation;
            for (const int64 Current : Samples)
            {
                const FLDResourceMaxChangeResult Out = Change(ResourceInput(Pool, Current, Pair.From, Pair.To));
                const bool bForwardUnderflow = Pool == ELDResourcePool::HP && Current > 0 && Current * Pair.To / Pair.From == 0;
                if (!Out.IsSuccess())
                {
                    const bool bExpected = bForwardUnderflow && Out.Error.Code == EError::NumericUnderflow && !Out.Value.IsSet();
                    Underflows += bExpected ? 1 : 0;
                    Violations += bExpected ? 0 : 1;
                    continue;
                }
                const int64 Converted = Out.Value->NewCurrentP2;
                bool bViolation = bForwardUnderflow || Converted * Pair.From > Current * Pair.To;
                // A refused return trip is not a gain; only an HP underflow may refuse it.
                const FLDResourceMaxChangeResult Back = Change(ResourceInput(Pool, Converted, Pair.To, Pair.From));
                const bool bBackUnderflow = Pool == ELDResourcePool::HP && Converted > 0 && Converted * Pair.From / Pair.To == 0;
                if (Back.IsSuccess())
                {
                    const int64 Returned = Back.Value->NewCurrentP2;
                    bViolation = bViolation || bBackUnderflow || Returned > Current || Returned * Pair.To > Converted * Pair.From;
                }
                else
                {
                    bViolation = bViolation || !bBackUnderflow || Back.Error.Code != EError::NumericUnderflow;
                }
                if (bViolation && FirstViolation.IsEmpty())
                {
                    FirstViolation = FString::Printf(TEXT("current %lld"), Current);
                }
                Violations += bViolation ? 1 : 0;
            }
            bGood &= Test.TestTrue(Label + TEXT(": no step raises the ratio and no round trip gains P2"), Violations == 0);
            if (Violations != 0)
            {
                Test.AddInfo(Label + TEXT(": first violation at ") + FirstViolation);
            }
            const bool bShrinksHP = Pool == ELDResourcePool::HP && Pair.To < Pair.From;
            bGood &= Test.TestTrue(Label + TEXT(": underflow refusals occur only for a shrinking positive HP"),
                bShrinksHP ? Underflows > 0 : Underflows == 0);
        }
    }
    return bGood;
}

bool SameRational(const FLDDemoRational& Value, int64 Numerator, int64 Denominator)
{
    return Value.Denominator > 0 && Denominator > 0 && Value.Numerator * Denominator == Numerator * Value.Denominator;
}

FLDTemporaryAttributeTerms Terms(TArray<FLDDemoStatBonus> Bonuses, int64 SlowBp = 0)
{
    FLDTemporaryAttributeTerms Result;
    Result.Bonuses = MoveTemp(Bonuses);
    Result.MoveSlowBp = SlowBp;
    return Result;
}

FLDDemoStatBonus TempBonus(ELDDemoBonusStat Stat, int64 Amount)
{
    FLDDemoStatBonus Bonus;
    Bonus.Stat = Stat;
    Bonus.Amount = Amount;
    return Bonus;
}

bool Apply(FAutomationTestBase& Test, const FString& Label, const FLDAttributeProjection& Build,
    const FLDTemporaryAttributeTerms& Temporary, const FLDDemoContentSnapshot& Catalog, FLDAttributeProjection& Out)
{
    const FLDAttributeProjectionResult Result = LDAttributeProjection::ApplyTemporary(Build, Temporary, Catalog);
    if (!Test.TestTrue(Label + TEXT(": temporary projection succeeds"), Result.IsSuccess()))
    {
        Test.AddError(Label + TEXT(": ") + Result.Error.Field + TEXT(": ") + Result.Error.Message);
        return false;
    }
    Out = Result.Value.GetValue();
    return true;
}

bool RunTemporaryTerms(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadAttributeFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    FLDAttributeProjection Build, Out;
    if (!ProjectBuild(Test, TEXT("Level 1 character"), MakeBuild(1), *Catalog, Build))
    {
        return false;
    }
    bool bGood = true;
    const FLDDemoRational& BaseSpeed = P.MoveSpeedCmPerSec.Base;
    const int32 MoveRow = int32(EAttribute::MoveSpeed);
    if (!Apply(Test, TEXT("No terms"), Build, FLDTemporaryAttributeTerms(), *Catalog, Out)) { return false; }
    bGood &= Test.TestTrue(TEXT("Empty terms keep the build projection"),
        Out.Final.ADP2 == Build.Final.ADP2 && SameRational(Out.Final.MoveSpeedCmPerSec, BaseSpeed.Numerator, BaseSpeed.Denominator));
    if (!Apply(Test, TEXT("Slow 30%"), Build, Terms({}, 3000), *Catalog, Out)) { return false; }
    bGood &= Test.TestTrue(TEXT("A 30% slow is a negative term of the same move-speed formula"),
        SameRational(Out.Final.MoveSpeedCmPerSec, BaseSpeed.Numerator * 7, BaseSpeed.Denominator * 10)
        && SameRational(Out.Contributions[MoveRow].Temporary.AdditiveRatio, -3, 10)
        && SameRational(Out.Contributions[MoveRow].Final, BaseSpeed.Numerator * 7, BaseSpeed.Denominator * 10));
    bGood &= Test.TestTrue(TEXT("Other attributes are untouched by a slow"), Out.Final.ADP2 == Build.Final.ADP2
        && SameRational(Out.Final.AttackSpeed, Build.Final.AttackSpeed.Numerator, Build.Final.AttackSpeed.Denominator));
    if (!Apply(Test, TEXT("Haste 50% and slow 30%"), Build,
        Terms({TempBonus(ELDDemoBonusStat::MoveSpeedBonusRatio, 5000)}, 3000), *Catalog, Out)) { return false; }
    bGood &= Test.TestTrue(TEXT("Timed move speed and a slow add in one ratio"),
        SameRational(Out.Final.MoveSpeedCmPerSec, BaseSpeed.Numerator * 12, BaseSpeed.Denominator * 10));
    if (!Apply(Test, TEXT("Slow 99.99%"), Build, Terms({}, 9999), *Catalog, Out)) { return false; }
    bGood &= Test.TestTrue(TEXT("A slow never takes move speed below its catalog minimum"),
        SameRational(Out.Final.MoveSpeedCmPerSec, P.MoveSpeedCmPerSec.Min.Numerator, P.MoveSpeedCmPerSec.Min.Denominator)
        && Out.Contributions[MoveRow].bClamped);
    if (!Apply(Test, TEXT("Attack speed 60%"), Build,
        Terms({TempBonus(ELDDemoBonusStat::AttackSpeedBonusRatio, 6000)}), *Catalog, Out)) { return false; }
    const FLDDemoRational& BaseRate = P.AttackSpeed.Base;
    bGood &= Test.TestTrue(TEXT("Timed attack speed adds to the build ratio"),
        SameRational(Out.Final.AttackSpeed, BaseRate.Numerator * (10000 + 6000), BaseRate.Denominator * 10000));
    if (!Apply(Test, TEXT("AD 22%"), Build, Terms({TempBonus(ELDDemoBonusStat::ADBonusRatio, 2200)}), *Catalog, Out)) { return false; }
    bGood &= Test.TestEqual(TEXT("A percent AD bonus floors to P2"), Out.Final.ADP2, Build.Final.ADP2 * 12200 / 10000);
    if (!Apply(Test, TEXT("Resistance +20"), Build, Terms({TempBonus(ELDDemoBonusStat::ResistFlat, 2000)}), *Catalog, Out)) { return false; }
    bGood &= Test.TestTrue(TEXT("Timed flat resistance adds once"), Out.Final.ResistP2 == Build.Final.ResistP2 + 2000);
    if (!Apply(Test, TEXT("Resistance beyond the cap"), Build, Terms({TempBonus(ELDDemoBonusStat::ResistFlat, P.Resist.MaxP2)}), *Catalog, Out))
    {
        return false;
    }
    bGood &= Test.TestTrue(TEXT("A temporary term clamps to the catalog bound instead of refusing"),
        Out.Final.ResistP2 == P.Resist.MaxP2 && Out.Contributions[int32(EAttribute::Resist)].bClamped);
    const auto Refused = [&Test, &Build, &Catalog](const FString& Label, const FLDTemporaryAttributeTerms& Bad)
    {
        const FLDAttributeProjectionResult Result = LDAttributeProjection::ApplyTemporary(Build, Bad, *Catalog);
        return Test.TestTrue(Label, !Result.IsSuccess() && !Result.Value.IsSet() && Result.Error.Code == EError::InputDomain);
    };
    bGood &= Refused(TEXT("A temporary resource maximum is refused"), Terms({TempBonus(ELDDemoBonusStat::MaxHPFlat, 100)}));
    bGood &= Refused(TEXT("A negative temporary bonus is refused"), Terms({TempBonus(ELDDemoBonusStat::ADFlat, -1)}));
    bGood &= Refused(TEXT("A full slow is refused"), Terms({}, 10000));
    FLDAttributeProjection Camp;
    Camp.Final.MoveSpeedCmPerSec = MakeRational(400);
    Camp.Final.ADP2 = 1000;
    if (!Apply(Test, TEXT("Camp member slow"), Camp, Terms({}, 3000), *Catalog, Out)) { return false; }
    bGood &= Test.TestTrue(TEXT("A body without contribution rows slows from its final speed"),
        SameRational(Out.Final.MoveSpeedCmPerSec, 280, 1) && Out.Final.ADP2 == 1000 && Out.Contributions.IsEmpty());
    return bGood;
}

// The conditional low-HP bonus (low_hp_stat_bonus, B15): its stats join the temporary terms only strictly below the
// threshold, and never the build projection itself.
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionLevelsTest, "Lockdown.Rules.DemoAttributeProjection.ApprovedLevels",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionLevelsTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunApprovedLevels(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionStatPointsTest, "Lockdown.Rules.DemoAttributeProjection.StatPoints",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionStatPointsTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunStatPoints(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionCardStatPointsTest, "Lockdown.Rules.DemoAttributeProjection.CardStatPoints",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionCardStatPointsTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunCardStatPoints(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionMilestoneTiersTest, "Lockdown.Rules.DemoAttributeProjection.MilestoneTiers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoAttributeProjectionMilestoneTiersTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunMilestoneTiers(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionEnvelopeTest, "Lockdown.Rules.DemoAttributeProjection.Envelope",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionEnvelopeTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunEnvelope(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionRefusalsTest, "Lockdown.Rules.DemoAttributeProjection.Refusals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionRefusalsTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunRefusals(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionResourceMaxChangeTest,
    "Lockdown.Rules.DemoAttributeProjection.ResourceMaxChange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionResourceMaxChangeTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunResourceMaxChange(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoAttributeProjectionTemporaryTermsTest,
    "Lockdown.Rules.DemoAttributeProjection.TemporaryTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoAttributeProjectionTemporaryTermsTest::RunTest(const FString& Parameters)
{
    return LDAttributeProjectionTests::RunTemporaryTerms(*this);
}

#endif