#include "Combat/LDSkillCraft.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDHUDModel.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "LDTestApprovedFixture.h"

// The safety net of the skill architecture migration (docs/systems/SKILL_ARCHITECTURE.md, stage 0): every build card on
// every crafted delivery compiles to exactly the terms recorded in Golden/*.txt, and every place the build page's preview
// (LDHUD::CraftTerms) differs from that compile is recorded too. A change to either file must be deliberate: the failing
// run writes the new text to Saved/Golden; review the diff and copy it over.
namespace LDSkillCompileGoldenDetail
{
    constexpr uint8 GoldenLevel = 10;

    // A struct's fields that differ from a default one, as UE writes them.
    template <typename T>
    FString Fields(const T& Value)
    {
        const T Default{};
        FString Out;
        T::StaticStruct()->ExportText(Out, &Value, &Default, nullptr, PPF_None, nullptr);
        return Out;
    }

    FString Cm(const FLDDemoRational& Value) { return FString::Printf(TEXT("%lld/%lld"), Value.Numerator, Value.Denominator); }

    // Fixed stats, so the stat_scale cards have something to grow from.
    void GiveStats(FLDAttributeProjection& Projection)
    {
        Projection.Final.MaxHPP2 = 200000;
        Projection.Final.ADP2 = 15000;
        Projection.Final.APP2 = 15000;
        Projection.Final.ResistP2 = 8000;
        Projection.Final.MoveSpeedCmPerSec.Numerator = 400;
        Projection.Final.MoveSpeedCmPerSec.Denominator = 1;
    }

    bool Compile(const FLDDemoContentSnapshot& Content, const FLDDemoAbilityDefinition& Blank,
        TConstArrayView<const FLDDemoCardDefinition*> Cards, bool bNonAttack, FLDCombatActiveTerms& Terms, FString& Error)
    {
        const FLDDemoAbilityValues* Base = Content.FindValues(Blank, GoldenLevel);
        if (!Base) { Error = TEXT("no values"); return false; }
        FLDAttributeProjection Projection;
        GiveStats(Projection);
        uint16 Serial = 1;
        for (const FLDDemoCardDefinition* Card : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = FName(*Card->Id);
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = FName(*Blank.Id);
            Term.Level = GoldenLevel;
        }
        if (bNonAttack) { Projection.NonAttackActives.Add(FName(*Blank.Id)); }
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = FName(*Blank.Id);
        Terms.Target = Blank.Target;
        Terms.WindupMs = Blank.WindupMs;
        Terms.Values = *Base;
        return LDCombatSourceRules::CompileCardActive(Projection, Source, &Content, Terms, Error);
    }

    FString Describe(const FLDCombatActiveTerms& Terms)
    {
        FString Out = FString::Printf(TEXT("  target %s\n  cost=%lld cooldown=%lld windup=%lld"), *Fields(Terms.Target),
            Terms.Values.MomentumCostP2, Terms.Values.CooldownMs, Terms.WindupMs);
        // The multipliers the release still applies on its own; stage 4 folds them into the compile.
        Out += FString::Printf(TEXT(" package=%lld dash=%lld cd=%lld area=%lld crit=%lld speed=%.2f push=%lld split=%d/%s recast=%d/%lld\n"),
            Terms.PackageScaleBp, Terms.DashScaleBp, Terms.CooldownScaleBp, Terms.AreaBp, Terms.SkillCritChanceBp,
            Terms.TravelSpeedBonusCmPerSec, Terms.TravelPushDeltaBp, Terms.DashExtraCharges, *Cm(Terms.DashChargeDistanceCm),
            Terms.AutoRecasts, Terms.AutoRecastScaleBp);
        for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects) { Out += TEXT("  effect ") + Fields(Effect) + TEXT("\n"); }
        if (Terms.PullTerms.IsSet()) { Out += TEXT("  pull ") + Fields(Terms.PullTerms.GetValue()) + TEXT("\n"); }
        return Out;
    }

    FString DashCm(const FLDDemoAbilityValues& Values)
    {
        FString Out;
        for (const FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            const ELDDemoEffectOp Op = Effect.GetOp();
            if (Op == ELDDemoEffectOp::Dash || Op == ELDDemoEffectOp::DashBack || Op == ELDDemoEffectOp::Leap)
            { Out += Cm(Effect.DistanceCm) + TEXT("@") + LexToString(Effect.DurationMs) + TEXT(";"); }
        }
        return Out;
    }

    bool Carries(const FLDDemoCardDefinition& Card, TConstArrayView<ELDDemoEffectOp> Ops)
    {
        return Card.Effects.ContainsByPredicate([Ops](const FLDDemoEffectDefinition& Effect) { return Ops.Contains(Effect.GetOp()); });
    }

    // Compares Text with Golden/<Name> beside the tests; on a difference writes the new text to Saved/Golden.
    bool MatchesGolden(FAutomationTestBase& Test, const TCHAR* Name, const FString& Text)
    {
        const FString Golden = FPaths::Combine(FPaths::ProjectDir(), TEXT("Source/LockdownTests/Golden"), Name);
        FString Expected;
        const bool bRead = FFileHelper::LoadFileToString(Expected, *Golden);
        Expected.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
        if (bRead && Expected.Equals(Text, ESearchCase::CaseSensitive)) { return true; }
        const FString Fresh = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Golden"), Name);
        FFileHelper::SaveStringToFile(Text, *Fresh, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        Test.AddError(FString::Printf(TEXT("%s differs from %s. Review %s and copy it over if the change is intended."),
            Name, *Golden, *Fresh));
        return false;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCompileGoldenTest, "Lockdown.Rules.SkillArchitecture.CompileGolden",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillCompileGoldenTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    FString Compiled, Preview;
    for (const FLDDemoAbilityDefinition& Blank : Content->Get().Abilities)
    {
        for (const FLDDemoCardDefinition& Card : Content->Get().Cards)
        {
            if (Card.Form != ELDCardForm::Build || !LDSkillCraft::Fits(Blank.Target.Mode, Card)) { continue; }
            struct FCase { int32 Copies; bool bNonAttack; };
            for (const FCase Case : {FCase{1, false}, FCase{2, false}, FCase{1, true}})
            {
                const FString Head = FString::Printf(TEXT("%s + %s x%d%s\n"), *Blank.Id, *Card.Id, Case.Copies,
                    Case.bNonAttack ? TEXT(" non-attack") : TEXT(""));
                FLDCombatActiveTerms Terms;
                FString Error;
                TArray<const FLDDemoCardDefinition*> Installed;
                Installed.Init(&Card, Case.Copies);
                if (!Compile(*Content, Blank, Installed, Case.bNonAttack, Terms, Error))
                {
                    Compiled += Head + TEXT("  refused ") + Error + TEXT("\n");
                    continue;
                }
                Compiled += Head + Describe(Terms);

                TArray<FName> Cards;
                for (int32 Copy = 0; Copy < Case.Copies; ++Copy) { Cards.Add(FName(*Card.Id)); }
                // The preview reads the owner's final attributes, as the compile does.
                FLDAttributeProjection Owner;
                GiveStats(Owner);
                const LDHUD::FCraftTerms Shown = LDHUD::CraftTerms(Content->Get(), Blank, GoldenLevel, Cards, Case.bNonAttack, &Owner.Final);
                if (!Shown.bValid) { Preview += Head + TEXT("  preview refused\n"); continue; }
                FString Differs;
                if (Cm(Shown.Target.RangeCm) != Cm(Terms.Target.RangeCm)) { Differs += TEXT(" range"); }
                if (Cm(Shown.Target.ProjectileSpeedCmPerSec) != Cm(Terms.Target.ProjectileSpeedCmPerSec)) { Differs += TEXT(" speed"); }
                if (Shown.AreaBp != Terms.AreaBp) { Differs += TEXT(" area"); }
                if (DashCm(Shown.Values) != DashCm(Terms.Values)) { Differs += TEXT(" dash"); }
                if (!Differs.IsEmpty()) { Preview += Head + TEXT("  differs:") + Differs + TEXT("\n"); }
            }
        }
    }
    // Modifier cards together with the cards that bring a move or an area: the combinations the migration changes.
    const ELDDemoEffectOp Modifiers[] = {ELDDemoEffectOp::Reshape, ELDDemoEffectOp::DeliveryAmp, ELDDemoEffectOp::Charge,
        ELDDemoEffectOp::HomeTurf};
    const ELDDemoEffectOp Carried[] = {ELDDemoEffectOp::Dash, ELDDemoEffectOp::DashBack, ELDDemoEffectOp::Leap, ELDDemoEffectOp::Zone,
        ELDDemoEffectOp::GroundImpact, ELDDemoEffectOp::ContactTrap, ELDDemoEffectOp::Bag, ELDDemoEffectOp::SelfArea};
    FString Pairs;
    for (const FLDDemoAbilityDefinition& Blank : Content->Get().Abilities)
    {
        for (const FLDDemoCardDefinition& Modifier : Content->Get().Cards)
        {
            if (Modifier.Form != ELDCardForm::Build || !Carries(Modifier, Modifiers)) { continue; }
            for (const FLDDemoCardDefinition& Other : Content->Get().Cards)
            {
                if (&Other == &Modifier || Other.Form != ELDCardForm::Build || !Carries(Other, Carried)) { continue; }
                const FLDDemoAbilityValues* Base = Content->FindValues(Blank, GoldenLevel);
                const TArray<const FLDDemoCardDefinition*> Installed = {&Other, &Modifier};
                if (!Base || !LDSkillCraft::Composes(Blank.Target.Mode, *Base, Installed)) { continue; }
                const FString Head = FString::Printf(TEXT("%s + %s + %s\n"), *Blank.Id, *Other.Id, *Modifier.Id);
                FLDCombatActiveTerms Terms;
                FString Error;
                Pairs += Compile(*Content, Blank, Installed, false, Terms, Error)
                    ? Head + Describe(Terms) : Head + TEXT("  refused ") + Error + TEXT("\n");
            }
        }
    }
    TestTrue(TEXT("Cards were compiled"), !Compiled.IsEmpty() && !Pairs.IsEmpty());
    MatchesGolden(*this, TEXT("SkillCompile.txt"), Compiled);
    MatchesGolden(*this, TEXT("SkillPreviewGaps.txt"), Preview);
    MatchesGolden(*this, TEXT("SkillCompilePairs.txt"), Pairs);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillReachAreaTest, "Lockdown.Rules.SkillArchitecture.ReachAndArea",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillReachAreaTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const auto Card = [&Content](const TCHAR* Id)
    { return Content->Get().Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const auto Blank = [&Content](const TCHAR* Id)
    { return Content->Get().Abilities.FindByPredicate([Id](const FLDDemoAbilityDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoCardDefinition* Bolt = Card(TEXT("build_bolt"));
    const FLDDemoCardDefinition* Reach = Card(TEXT("card_long_reach"));
    const FLDDemoAbilityDefinition* Throw = Blank(TEXT("craft_q_directional"));
    if (!TestTrue(TEXT("The fixture has the cards and the direction skill"), Bolt && Reach && Throw)) { return false; }
    const auto DashOf = [](const FLDCombatActiveTerms& Terms)
    {
        const FLDDemoEffectDefinition* Dash = Terms.Values.Effects.FindByPredicate(
            [](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Dash; });
        return Dash && Dash->DistanceCm.Denominator > 0 ? double(Dash->DistanceCm.Numerator) / double(Dash->DistanceCm.Denominator) : 0.;
    };
    FLDCombatActiveTerms Plain, Far;
    FString Error;
    const TArray<const FLDDemoCardDefinition*> One = {Bolt};
    const TArray<const FLDDemoCardDefinition*> Both = {Bolt, Reach};
    if (!TestTrue(TEXT("Both compile: ") + Error, Compile(*Content, *Throw, One, false, Plain, Error)
        && Compile(*Content, *Throw, Both, false, Far, Error))) { return false; }
    // 站远点照样抽你 lengthens the dash 开溜 brings to a direction skill, as well as the skill's range.
    TestTrue(TEXT("The card dash grows with reach on a direction skill"),
        DashOf(Plain) > 0. && FMath::IsNearlyEqual(DashOf(Far), DashOf(Plain) * 1.3, .01));
    return true;
}

// Area grows what an area reaches: 引力's centre pull still reaches the centre from the grown edge (its fling stays), and
// 传染's next jump looks as much farther.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillAreaReachTest, "Lockdown.Rules.SkillArchitecture.AreaReach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillAreaReachTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const auto Card = [&Content](const TCHAR* Id)
    { return Content->Get().Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const auto Blank = [&Content](const TCHAR* Id)
    { return Content->Get().Abilities.FindByPredicate([Id](const FLDDemoAbilityDefinition& Row) { return Row.Id == Id; }); };
    const auto CmOf = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    const auto Row = [](const FLDCombatActiveTerms& Terms, ELDDemoEffectOp Op)
    { return Terms.Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; }); };
    const FLDDemoCardDefinition* Gravity = Card(TEXT("build_gravity"));
    const FLDDemoCardDefinition* Contagion = Card(TEXT("build_contagion"));
    const FLDDemoCardDefinition* Bulk = Card(TEXT("build_bulk"));
    const FLDDemoAbilityDefinition* Ground = Blank(TEXT("craft_q_ground"));
    const FLDDemoAbilityDefinition* Locked = Blank(TEXT("craft_q_targeted"));
    if (!TestTrue(TEXT("The fixture has the cards and the skills"), Gravity && Contagion && Bulk && Ground && Locked)) { return false; }
    FString Error;
    FLDCombatActiveTerms Plain, Grown;
    if (!TestTrue(TEXT("引力 compiles with and without 膀大腰圆: ") + Error,
        Compile(*Content, *Ground, {Gravity}, false, Plain, Error) && Compile(*Content, *Ground, {Gravity, Bulk}, false, Grown, Error))) { return false; }
    const FLDDemoEffectDefinition* PlainZone = Row(Plain, ELDDemoEffectOp::Zone);
    const FLDDemoEffectDefinition* GrownZone = Row(Grown, ELDDemoEffectOp::Zone);
    const FLDDemoEffectDefinition* PlainPush = Row(Plain, ELDDemoEffectOp::Knockback);
    const FLDDemoEffectDefinition* GrownPush = Row(Grown, ELDDemoEffectOp::Knockback);
    if (!TestTrue(TEXT("Both carry the zone, the push and the centre pull"), PlainZone && GrownZone && PlainPush && GrownPush
        && Plain.PullTerms.IsSet() && Grown.PullTerms.IsSet())) { return false; }
    const double Ratio = CmOf(GrownZone->RadiusCm) / CmOf(PlainZone->RadiusCm);
    TestTrue(FString::Printf(TEXT("The centre pull grows with the zone (x%.3f)"), Ratio), Ratio > 1.01
        && FMath::IsNearlyEqual(CmOf(Grown.PullTerms->DistanceCm), CmOf(Plain.PullTerms->DistanceCm) * Ratio, .01));
    TestTrue(TEXT("The push it turns grows by the same length (the fling stays)"),
        FMath::IsNearlyEqual(CmOf(GrownPush->DistanceCm) - CmOf(Grown.PullTerms->DistanceCm),
            CmOf(PlainPush->DistanceCm) - CmOf(Plain.PullTerms->DistanceCm), .01));

    FLDCombatActiveTerms Chain, Wider;
    if (!TestTrue(TEXT("传染 compiles with and without 膀大腰圆: ") + Error,
        Compile(*Content, *Locked, {Contagion}, false, Chain, Error) && Compile(*Content, *Locked, {Contagion, Bulk}, false, Wider, Error))) { return false; }
    const FLDDemoEffectDefinition* Jump = Row(Chain, ELDDemoEffectOp::ChainBounce);
    const FLDDemoEffectDefinition* Far = Row(Wider, ELDDemoEffectOp::ChainBounce);
    TestTrue(TEXT("传染 looks farther for its next body"), Jump && Far && CmOf(Far->RadiusCm) > CmOf(Jump->RadiusCm) * 1.01
        && FMath::IsNearlyEqual(CmOf(Far->RadiusCm) / CmOf(Jump->RadiusCm), double(Wider.AreaBp) / double(Chain.AreaBp), .001));
    int32 Offending = INDEX_NONE;
    const FLDDemoAbilityValues* Values = Content->FindValues(*Locked, GoldenLevel);
    TestTrue(TEXT("An area card acts on a locked skill that chains"), Values
        && LDSkillCraft::Legal(Locked->Target.Mode, *Values, {Contagion, Bulk}, Offending));
    return true;
}

// 地头蛇 covers the controls 按住了就放大 lengthens (a tape's stun and slow, a crash's stuns, a composed wall stun) and every
// creation's life (a tape, a stake, an escort board, a ground mark).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillHomeTurfTest, "Lockdown.Rules.SkillArchitecture.HomeTurf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillHomeTurfTest::RunTest(const FString& Parameters)
{
    FLDCombatActiveTerms Terms;
    const auto Add = [&Terms](ELDDemoEffectOp Op) -> int32
    {
        FLDDemoEffectDefinition& Effect = Terms.Values.Effects.AddDefaulted_GetRef();
        Effect.Opcode = static_cast<uint16>(Op);
        Effect.DurationMs = 1000;
        Effect.SecondaryDurationMs = 1000;
        Effect.ExtraDurationMs = 1000;
        return Terms.Values.Effects.Num() - 1;
    };
    Terms.Values.Effects.AddDefaulted_GetRef().Opcode = static_cast<uint16>(ELDDemoEffectOp::HomeTurf);
    Terms.Values.Effects.Last().RatioBp = 5000;
    const int32 Tape = Add(ELDDemoEffectOp::Tape), Stake = Add(ELDDemoEffectOp::LinkLine), Board = Add(ELDDemoEffectOp::EscortBag),
        Crash = Add(ELDDemoEffectOp::PushCrash), Push = Add(ELDDemoEffectOp::Knockback), Mark = Add(ELDDemoEffectOp::GroundMark);
    LDCombatSourceRules::ApplyHomeTurf(Terms);
    const auto& E = Terms.Values.Effects;
    TestTrue(TEXT("A tape lives longer and its stun and slow hold longer"),
        E[Tape].DurationMs == 1500 && E[Tape].SecondaryDurationMs == 1500 && E[Tape].ExtraDurationMs == 1500);
    TestTrue(TEXT("A stake and an escort board live longer"), E[Stake].DurationMs == 1500 && E[Board].DurationMs == 1500);
    TestTrue(TEXT("A crash's wall and body stuns hold longer"), E[Crash].DurationMs == 1500 && E[Crash].SecondaryDurationMs == 1500);
    TestEqual(TEXT("A push's composed wall stun holds longer"), E[Push].ExtraDurationMs, int64(1500));
    TestEqual(TEXT("A ground mark keeps the share its life grows by"), E[Mark].RatioBp, int64(5000));
    return true;
}

// 糖葫芦 on a locked skill: the flight going on through the target is the slot's directional flight grown by this release's
// area and travel speed, not the raw blank.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillPierceFlightTest, "Lockdown.Rules.SkillArchitecture.PierceFlight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillPierceFlightTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const auto Card = [&Content](const TCHAR* Id)
    { return Content->Get().Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const auto Blank = [&Content](const TCHAR* Id)
    { return Content->Get().Abilities.FindByPredicate([Id](const FLDDemoAbilityDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoCardDefinition* Skewer = Card(TEXT("build_skewer"));
    const FLDDemoCardDefinition* Contagion = Card(TEXT("build_contagion"));
    const FLDDemoCardDefinition* Bulk = Card(TEXT("build_bulk"));
    const FLDDemoAbilityDefinition* Locked = Blank(TEXT("craft_q_targeted"));
    const FLDDemoAbilityDefinition* Flight = Blank(TEXT("craft_q_directional"));
    if (!TestTrue(TEXT("The fixture has the cards and the skills"), Skewer && Contagion && Bulk && Locked && Flight)) { return false; }
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("糖葫芦 with an area card compiles: ") + Error,
        Compile(*Content, *Locked, {Skewer, Contagion, Bulk}, false, Terms, Error))) { return false; }
    Terms.TravelSpeedBonusCmPerSec = 100.;
    const auto CmOf = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    double Speed = 0., Radius = 0.;
    LDCombatSourceRules::PierceFlightShape(Flight->Target, Terms, Speed, Radius);
    TestTrue(FString::Printf(TEXT("The flight is as wide as the release's area grows it (%.1f cm, area %lld)"), Radius, Terms.AreaBp),
        Terms.AreaBp > 10000 && FMath::IsNearlyEqual(Radius, CmOf(Flight->Target.ProjectileRadiusCm) * double(Terms.AreaBp) / 10000., .01));
    TestTrue(TEXT("The flight goes as much faster as the release sends things"),
        FMath::IsNearlyEqual(Speed, CmOf(Flight->Target.ProjectileSpeedCmPerSec) + 100., .01));
    return true;
}

// 挤开: the release keeps the push modifiers its shove takes; a skill whose own move is a recoil (it leaves the body it
// strikes) still refuses the card, naming the dash or leap it needs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillShoveTermsTest, "Lockdown.Rules.SkillArchitecture.ShoveTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillShoveTermsTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Defs = Content->Get();
    const auto Card = [&Defs](const TCHAR* Id) { return Defs.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const auto Blank = [&Defs](const TCHAR* Id) { return Defs.Abilities.FindByPredicate([Id](const FLDDemoAbilityDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoCardDefinition* Bolt = Card(TEXT("build_bolt"));
    const FLDDemoCardDefinition* Shove = Card(TEXT("build_shove_through"));
    const FLDDemoCardDefinition* Run = Card(TEXT("build_run_hit"));
    const FLDDemoAbilityDefinition* Throw = Blank(TEXT("craft_q_directional"));
    const FLDDemoAbilityDefinition* Self = Blank(TEXT("craft_q_self"));
    if (!TestTrue(TEXT("The fixture has the cards and the skills"), Bolt && Shove && Run && Throw && Self)) { return false; }
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("开溜 + 挤开 + 助跑 compiles: ") + Error, Compile(*Content, *Throw, {Bolt, Shove, Run}, false, Terms, Error))) { return false; }
    TestTrue(TEXT("Standing still accelerates the dash without extending the shove"), Terms.PushAddCm == 0. && Terms.TravelSpeedBonusCmPerSec > 0.);
    Terms = {};
    Terms.RunUp = {120., 400.};
    if (!Compile(*Content, *Throw, {Bolt, Shove, Run}, false, Terms, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Half a run adds 60 cm to the shove"), FMath::IsNearlyEqual(Terms.PushAddCm, 60., .01));
    LDCombatSourceRules::ScaleReleaseEffects(Terms, 15000, true);
    TestTrue(TEXT("\"效果变大\" grows it too"), Terms.PushScaleBp == 15000 && FMath::IsNearlyEqual(Terms.PushAddCm, 90., .01));

    FLDGrowthBuild Build = LDProgression::StartBuild(Defs);
    Build.Level = uint8(FMath::Clamp(Defs.Progression.MaxLevel, 1, int32(MAX_uint8)));
    Build.Actives = {{FName(*Self->Id), uint8(FMath::Max(LDProgression::CraftedSlot(*Self), 0))}};
    FLDCardTarget On;
    On.Kind = ELDCardTargetKind::Skill;
    On.Active = FName(*Self->Id);
    FLDCardInstance& Recoil = Build.Cards.AddDefaulted_GetRef();
    Recoil.Serial = Build.NextCardSerial++;
    Recoil.Id = FName(TEXT("build_recoil"));
    Recoil.Target = On;
    FLDCardInstance& Owned = Build.Cards.AddDefaulted_GetRef();
    Owned.Serial = Build.NextCardSerial++;
    Owned.Id = FName(TEXT("build_shove_through"));
    const LDProgression::FInstallCheck Check = LDProgression::CheckInstall(Defs, Build, Owned.Id, On, Owned.Serial);
    const FString Reason = LDHUD::InstallFitReason(Check, Defs, 1, 8);
    TestTrue(TEXT("A recoil-only skill refuses 挤开 and asks for a dash or a leap: ") + Reason,
        Check.Fit == LDProgression::EInstallFit::MissingTerms && Check.bNeedsRam && Reason.Contains(TEXT("冲刺或跳跃"))
        && !Reason.Contains(TEXT("自身位移")));
    TestTrue(TEXT("The card's own terms name a dash or a leap"), LDHUD::CardTermsLine(&Defs, FName(TEXT("build_shove_through"))).Contains(TEXT("冲刺或跳跃")));
    return true;
}

namespace LDSkillCompileGoldenDetail
{
    // Whether the approved cards Ids (copies repeated) are a legal set on the approved blank BlankId (LDSkillCraft::Legal);
    // OutMissing: what the newest offending card misses.
    bool LegalOn(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Content, const TCHAR* BlankId, TArray<const TCHAR*> Ids,
        bool bNonAttack, uint16& OutMissing, int64 CostP2 = -1)
    {
        const FLDDemoAbilityDefinition* Blank = Content.Get().Abilities.FindByPredicate([BlankId](const FLDDemoAbilityDefinition& Row) { return Row.Id == BlankId; });
        const FLDDemoAbilityValues* Base = Blank ? Content.FindValues(*Blank, GoldenLevel) : nullptr;
        TArray<const FLDDemoCardDefinition*> Cards;
        for (const TCHAR* Id : Ids)
        {
            Cards.Add(Content.Get().Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }));
            if (!Cards.Last()) { Test.AddError(FString(TEXT("No card ")) + Id); return false; }
        }
        if (!Base) { Test.AddError(FString(TEXT("No blank ")) + BlankId); return false; }
        FLDDemoAbilityValues Values = *Base;
        if (CostP2 >= 0) { Values.MomentumCostP2 = CostP2; }
        int32 Offending = INDEX_NONE;
        const bool bLegal = LDSkillCraft::Legal(Blank->Target.Mode, Values, Cards, Offending, bNonAttack);
        OutMissing = Cards.IsValidIndex(Offending) ? LDSkillCraft::Missing(Blank->Target.Mode, Values, Cards, *Cards[Offending], bNonAttack) : 0;
        return bLegal;
    }

    constexpr uint16 ClauseBit(ELDSkillClause Clause) { return uint16(1u << uint8(Clause)); }
}

// 接着来, 憋着的气 and 火上浇油 answer the skill's damaging hit: a 非攻击 skill has none, so they cannot sit there.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillHitCardsNonAttackTest, "Lockdown.Rules.SkillArchitecture.HitCardsNonAttack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillHitCardsNonAttackTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const TCHAR* const HitCards[] = {TEXT("card_next_up"), TEXT("card_held_breath")};
    for (const TCHAR* Id : HitCards)
    {
        uint16 Missing = 0;
        TestTrue(FString::Printf(TEXT("%s sits on an attacking skill"), Id), LegalOn(*this, *Content, TEXT("craft_q_ground"), {Id}, false, Missing));
        TestTrue(FString::Printf(TEXT("%s is refused on a 非攻击 skill for its missing damage"), Id),
            !LegalOn(*this, *Content, TEXT("craft_q_ground"), {Id}, true, Missing) && Missing == ClauseBit(ELDSkillClause::Damage));
    }
    return true;
}

// 弹弹乐 needs something that meets a wall: a flight, a push or a wall (a bag) of its own.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillBouncyHostTest, "Lockdown.Rules.SkillArchitecture.BouncyHost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillBouncyHostTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    uint16 Missing = 0;
    TestTrue(TEXT("弹弹乐 is refused on a self area that sends nothing off"),
        !LegalOn(*this, *Content, TEXT("craft_q_self"), {TEXT("build_bouncy")}, false, Missing) && Missing == ClauseBit(ELDSkillClause::Flies));
    TestTrue(TEXT("弹弹乐 sits on a flight"), LegalOn(*this, *Content, TEXT("craft_q_directional"), {TEXT("build_bouncy")}, false, Missing));
    TestTrue(TEXT("弹弹乐 sits beside a push"), LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_heavy"), TEXT("build_bouncy")}, false, Missing));
    TestTrue(TEXT("弹弹乐 sits beside a wall"), LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_wall"), TEXT("build_bouncy")}, false, Missing));
    return true;
}

// 双摊位 needs a bag, a trap or a zone it can lay again at its caster: a tape alone or a self release's own zone is refused.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillDoubleStallHostTest, "Lockdown.Rules.SkillArchitecture.DoubleStallHost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillDoubleStallHostTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    uint16 Missing = 0;
    TestTrue(TEXT("双摊位 sits beside a mine"), LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_mine"), TEXT("build_double_stall")}, false, Missing));
    TestTrue(TEXT("双摊位 sits beside a thrown zone"), LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_gravity"), TEXT("build_double_stall")}, false, Missing));
    TestTrue(TEXT("双摊位 is refused beside a tape alone"),
        !LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_tape"), TEXT("build_double_stall")}, false, Missing) && Missing == ClauseBit(ELDSkillClause::Zone));
    TestTrue(TEXT("双摊位 is refused beside a self release's own zone"),
        !LegalOn(*this, *Content, TEXT("craft_q_self"), {TEXT("build_gravity"), TEXT("build_double_stall")}, false, Missing));
    TestTrue(TEXT("双摊位 sits beside a self release's mine"), LegalOn(*this, *Content, TEXT("craft_q_self"), {TEXT("build_mine"), TEXT("build_double_stall")}, false, Missing));
    return true;
}

// 梭哈 pays the skill's momentum cost: a skill that costs none refuses it, with its own reason.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillAllInCostTest, "Lockdown.Rules.SkillArchitecture.AllInCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillAllInCostTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    uint16 Missing = 0;
    TestTrue(TEXT("梭哈 sits on a skill that costs momentum"), LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_all_in")}, false, Missing));
    TestTrue(TEXT("梭哈 is refused on a skill that costs nothing"),
        !LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_all_in")}, false, Missing, 0) && Missing == 0);
    TestTrue(TEXT("A card that brings a momentum cost lets it sit"),
        LegalOn(*this, *Content, TEXT("craft_q_ground"), {TEXT("build_gravity"), TEXT("build_all_in")}, false, Missing, 0));
    return true;
}

// "效果变大" / "效果 60%" scales every value but the direct damage the package multiplier carries.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillScaleEffectsTest, "Lockdown.Rules.SkillArchitecture.ScaleEffects",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillScaleEffectsTest::RunTest(const FString& Parameters)
{
    FLDCombatActiveTerms Terms;
    const auto Add = [&Terms](ELDDemoEffectOp Op)
    {
        FLDDemoEffectDefinition& Effect = Terms.Values.Effects.AddDefaulted_GetRef();
        Effect.Opcode = static_cast<uint16>(Op);
        Effect.BaseP2 = 1000;
        Effect.DurationMs = 1000;
        Effect.DistanceCm.Numerator = 200;
        Effect.DistanceCm.Denominator = 1;
        return Terms.Values.Effects.Num() - 1;
    };
    const int32 Damage = Add(ELDDemoEffectOp::Damage), Shield = Add(ELDDemoEffectOp::Shield), Stun = Add(ELDDemoEffectOp::Stun),
        Push = Add(ELDDemoEffectOp::Knockback), Dash = Add(ELDDemoEffectOp::Dash);
    const auto Cm = [&Terms](int32 Index)
    { return double(Terms.Values.Effects[Index].DistanceCm.Numerator) / double(Terms.Values.Effects[Index].DistanceCm.Denominator); };
    LDCombatSourceRules::ScaleReleaseEffects(Terms, 6000, true);
    TestEqual(TEXT("Direct damage is the package multiplier's"), Terms.Values.Effects[Damage].BaseP2, int64(1000));
    TestEqual(TEXT("A shield scales"), Terms.Values.Effects[Shield].BaseP2, int64(600));
    TestEqual(TEXT("A control time scales"), Terms.Values.Effects[Stun].DurationMs, int64(600));
    TestTrue(TEXT("A push and a dash scale"), FMath::IsNearlyEqual(Cm(Push), 120., .01) && FMath::IsNearlyEqual(Cm(Dash), 120., .01)
        && Terms.Values.Effects[Dash].DurationMs == 600);
    LDCombatSourceRules::ScaleReleaseEffects(Terms, 15000, false);
    TestTrue(TEXT("Without distances only the values grow"), Terms.Values.Effects[Shield].BaseP2 == 900
        && FMath::IsNearlyEqual(Cm(Dash), 120., .01));
    return true;
}

// 助跑 (stat_scale flight_speed) quickens the dash 开溜 brings: the compiled time already holds it, so the build page shows what
// a release runs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillDashSpeedFoldTest, "Lockdown.Rules.SkillArchitecture.DashSpeedFold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDSkillDashSpeedFoldTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCompileGoldenDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const auto Card = [&Content](const TCHAR* Id)
    { return Content->Get().Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoCardDefinition* Bolt = Card(TEXT("build_bolt"));
    const FLDDemoCardDefinition* Run = Card(TEXT("build_run_hit"));
    const FLDDemoAbilityDefinition* Skill = Content->Get().Abilities.FindByPredicate(
        [](const FLDDemoAbilityDefinition& Row) { return Row.Id == TEXT("craft_q_directional"); });
    if (!TestTrue(TEXT("The fixture has the cards and the skill"), Bolt && Run && Skill)) { return false; }
    FLDCombatActiveTerms Plain, Quick;
    FString Error;
    const TArray<const FLDDemoCardDefinition*> One = {Bolt};
    const TArray<const FLDDemoCardDefinition*> Both = {Bolt, Run};
    if (!TestTrue(TEXT("Both compile: ") + Error, Compile(*Content, *Skill, One, false, Plain, Error)
        && Compile(*Content, *Skill, Both, false, Quick, Error))) { return false; }
    const auto Dash = [](const FLDCombatActiveTerms& Terms)
    { return Terms.Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& E) { return E.GetOp() == ELDDemoEffectOp::Dash; }); };
    const FLDDemoEffectDefinition* Slow = Dash(Plain);
    const FLDDemoEffectDefinition* Fast = Dash(Quick);
    if (!TestTrue(TEXT("Both carry the dash"), Slow && Fast && Slow->DurationMs > 0 && Quick.TravelSpeedBonusCmPerSec > 0.)) { return false; }
    const double Cm = double(Slow->DistanceCm.Numerator) / double(Slow->DistanceCm.Denominator);
    const int64 Expected = FMath::Max<int64>(1, FMath::RoundToInt64(Cm * 1000. / (Cm * 1000. / double(Slow->DurationMs) + Quick.TravelSpeedBonusCmPerSec)));
    TestTrue(TEXT("The compiled dash time holds the speed term"), Fast->DurationMs < Slow->DurationMs && Fast->DurationMs == Expected);
    return true;
}

#endif
