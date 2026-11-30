#include "AI/LDOpponentPolicy.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/LDSkillCraft.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDProgressionRules.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

// Modular skill crafting compatibility over the approved catalog, no ids hard-coded: every build card on every crafted
// delivery, then every passive on top, is either refused before it is installed (LDProgression::CardTargetReason) or, once
// accepted, compiles into a release (LDOpponentPolicy::EffectiveActive, the same fold Combat compiles with). A card with a
// payload or a craft cost changes that release; a modifier-only card (reshape, triggers, growth) stays a card that Combat's
// card handlers read from its host, and a reshape is accepted only where one of its terms acts (LDSkillCraft::ReshapeActs).
// Nothing is accepted and then refused or inert.
namespace LDSkillCraftCompatibilityDetail
{
    // The highest level the blank has grown values for.
    uint8 TopLevel(const FLDDemoContentSnapshot& Content, const FLDDemoAbilityDefinition& Blank)
    {
        uint8 Level = 1;
        while (Level < MAX_uint8 && Content.FindValues(Blank, uint8(Level + 1))) { ++Level; }
        return Level;
    }

    FLDGrowthBuild BuildOf(const FLDDemoContentDefinitions& Content, const FLDOpponentSelf& Self)
    {
        FLDGrowthBuild Build = LDProgression::StartBuild(Content);
        Build.Level = Self.Level;
        for (const FLDOpponentActive& Active : Self.Actives) { Build.Actives.Add({FName(*Active.DefinitionId), Active.Slot}); }
        LDProgression::NormalizeBuild(Build);
        return Build;
    }

    // Whether the release fold reads Card: a payload joins the hit, a craft cost the windup and momentum.
    bool Folded(const FLDDemoCardDefinition& Card)
    {
        return Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {
            return LDSkillCraft::IsPayloadOp(Effect.GetOp()) || Effect.GetOp() == ELDDemoEffectOp::CraftCost;
        });
    }

    double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

    // Whether two compiled releases are the same: costs, times and every effect row's amounts.
    bool SameRelease(const FLDOpponentActiveTerms& A, const FLDOpponentActiveTerms& B)
    {
        if (A.WindupMs != B.WindupMs || A.Values.MomentumCostP2 != B.Values.MomentumCostP2 || A.Values.CooldownMs != B.Values.CooldownMs
            || A.Target.Mode != B.Target.Mode || Cm(A.Target.RangeCm) != Cm(B.Target.RangeCm)
            || A.Values.Effects.Num() != B.Values.Effects.Num())
        {
            return false;
        }
        for (int32 Index = 0; Index < A.Values.Effects.Num(); ++Index)
        {
            const FLDDemoEffectDefinition& X = A.Values.Effects[Index];
            const FLDDemoEffectDefinition& Y = B.Values.Effects[Index];
            if (X.Opcode != Y.Opcode || X.BaseP2 != Y.BaseP2 || X.ADRatioBp != Y.ADRatioBp || X.APRatioBp != Y.APRatioBp
                || X.AdaptiveRatioBp != Y.AdaptiveRatioBp || X.MaxHPRatioBp != Y.MaxHPRatioBp || X.Count != Y.Count
                || X.DurationMs != Y.DurationMs || X.RatioBp != Y.RatioBp || X.MultiplierBp != Y.MultiplierBp
                || Cm(X.RadiusCm) != Cm(Y.RadiusCm) || Cm(X.DistanceCm) != Cm(Y.DistanceCm))
            {
                return false;
            }
        }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftCompatibilityTest, "Lockdown.Rules.SkillCraft.Compatibility",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftCompatibilityTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftCompatibilityDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoContentDefinitions& Content = C.Get();
    TArray<const FLDDemoAbilityDefinition*> Blanks;
    TArray<const FLDDemoCardDefinition*> Builds, Passives;
    for (const FLDDemoAbilityDefinition& Row : Content.Abilities) { Blanks.Add(&Row); }
    for (const FLDDemoCardDefinition& Card : Content.Cards) { (Card.Form == ELDCardForm::Build ? Builds : Passives).Add(&Card); }
    if (!TestTrue(TEXT("The approved catalog has crafted blanks and build cards"), !Blanks.IsEmpty() && !Builds.IsEmpty())) { return false; }
    bool bGood = true;
    int32 Accepted = 0, Stacked = 0;
    for (const FLDDemoAbilityDefinition* Blank : Blanks)
    {
        const int32 Slot = LDProgression::CraftedSlot(*Blank);
        if (!TestTrue(Blank->Id + TEXT(" sits in a Q/W/E slot"), Slot >= 0 && Slot <= 2)) { bGood = false; continue; }
        FLDOpponentSelf Self;
        Self.Level = TopLevel(C, *Blank);
        Self.CardCapacity = 8;
        Self.Actives = {{Blank->Id, uint8(Slot)}};
        const FLDGrowthBuild Build = BuildOf(Content, Self);
        FString Error;
        FLDOpponentActiveTerms Bare;
        if (!TestTrue(Blank->Id + TEXT(" compiles bare ") + Error, LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Bare, Error)))
        {
            bGood = false;
            continue;
        }
        FLDCardTarget OnBlank;
        OnBlank.Kind = ELDCardTargetKind::Skill;
        OnBlank.Active = FName(*Blank->Id);
        for (const FLDDemoCardDefinition* Card : Builds)
        {
            const FString Pair = Card->Id + TEXT(" on ") + Blank->Id;
            if (LDProgression::CardTargetReason(Content, Build, FName(*Card->Id), OnBlank) != ELDGrowthReason::None) { continue; }
            ++Accepted;
            FLDOpponentSelf With = Self;
            FLDOpponentCard& Copy = With.Cards.AddDefaulted_GetRef();
            Copy.Serial = 1;
            Copy.DefinitionId = Card->Id;
            Copy.TargetKind = ELDCardTargetKind::Skill;
            Copy.TargetActive = Blank->Id;
            FLDOpponentActiveTerms Built;
            if (!TestTrue(Pair + TEXT(": an accepted card compiles ") + Error, LDOpponentPolicy::EffectiveActive(With, With.Actives[0], C, Built, Error)))
            {
                bGood = false;
                continue;
            }
            if (Folded(*Card)) { bGood &= TestFalse(Pair + TEXT(": an accepted card changes the release"), SameRelease(Bare, Built)); }
            // Every passive the build then accepts on its own place leaves the skill compiling.
            const FLDGrowthBuild Holding = BuildOf(Content, With);
            for (const FLDDemoCardDefinition* Passive : Passives)
            {
                FLDCardTarget Place;
                if (!LDProgression::DefaultCardTarget(Content, Holding, FName(*Passive->Id), Place)
                    || LDProgression::CardTargetReason(Content, Holding, FName(*Passive->Id), Place) != ELDGrowthReason::None)
                {
                    continue;
                }
                ++Stacked;
                FLDOpponentSelf Both = With;
                FLDOpponentCard& Extra = Both.Cards.AddDefaulted_GetRef();
                Extra.Serial = 2;
                Extra.DefinitionId = Passive->Id;
                Extra.TargetKind = Place.Kind;
                Extra.TargetActive = Place.Active.IsNone() ? FString() : Place.Active.ToString();
                Extra.Element = Place.Element;
                FLDOpponentActiveTerms Mixed;
                bGood &= TestTrue(Pair + TEXT(" + ") + Passive->Id + TEXT(": an accepted passive leaves the skill compiling ") + Error,
                    LDOpponentPolicy::EffectiveActive(Both, Both.Actives[0], C, Mixed, Error));
            }
        }
    }
    bGood &= TestTrue(TEXT("Some build card was accepted on a crafted delivery"), Accepted > 0);
    if (Passives.IsEmpty() || Stacked == 0) { AddInfo(TEXT("No passive was accepted on top of a crafted build.")); }
    return bGood;
}

#endif
