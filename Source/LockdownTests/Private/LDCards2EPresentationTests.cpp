#include "Character/LDHitVfx.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Misc/AutomationTest.h"
#include "UI/LDHUDModel.h"
#include "UI/LDWorldLabels.h"
#include "Vision/LDViewTypes.h"
#if WITH_DEV_AUTOMATION_TESTS

// Phase 2E 视听直觉 (LDCombatCards2E.cpp's presentation): 吨位碾压's 重锤 tag, 脑子转得快's arcs, 手感火热's gold ticks and the
// worn card looks (回春's ring, 补一脚's chase ring) with 再给我来一下's painted "×".
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCards2EPresentationTest, "Lockdown.Rules.Combat.Cards2E.Presentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCards2EPresentationTest::RunTest(const FString&)
{
    bool bGood = true;
    // 吨位碾压: the holder sees 重锤 over a unit whose authorized health share is below its own, never without one.
    {
        FLDObservedUnitView Unit;
        Unit.AuthorizedFieldMask = LDObservation::Health;
        Unit.Health.CurrentP2 = 40000;
        Unit.Health.MaxP2 = 100000;
        bGood &= TestTrue(TEXT("60% over a 40% unit presses it"), LDWorldLabels::PressesHealth(true, 30000, 50000, Unit));
        bGood &= TestFalse(TEXT("An equal share does not"), LDWorldLabels::PressesHealth(true, 20000, 50000, Unit));
        bGood &= TestFalse(TEXT("A lower share does not"), LDWorldLabels::PressesHealth(true, 10000, 50000, Unit));
        bGood &= TestFalse(TEXT("Only the card's holder sees it"), LDWorldLabels::PressesHealth(false, 30000, 50000, Unit));
        FLDObservedUnitView Hidden = Unit;
        Hidden.AuthorizedFieldMask = 0;
        bGood &= TestFalse(TEXT("Never without the unit's authorized health"), LDWorldLabels::PressesHealth(true, 30000, 50000, Hidden));
        bGood &= TestFalse(TEXT("Never without the own maximum"), LDWorldLabels::PressesHealth(true, 30000, 0, Unit));
    }
    // 脑子转得快: a bound Q/W/E armed by another slot's hit crackles cyan until its window closes on the clock.
    {
        LDHUD::FActionContext Context;
        Context.bOwnContext = true;
        Context.bPlaying = true;
        Context.bAlive = true;
        Context.bClock = true;
        Context.NowMs = 5000;
        LDHUD::FActionInput Slot;
        Slot.Slot = LDHUD::EActionSlot::W;
        Slot.bProjected = true;
        Slot.bHasSource = true;
        Slot.QuickWitUntilMs = 7000;
        bGood &= TestTrue(TEXT("Inside the window the slot shows its arcs"), LDHUD::Action(Slot, Context).bQuickWitArc);
        Context.NowMs = 7000;
        bGood &= TestFalse(TEXT("At the window's end they are gone"), LDHUD::Action(Slot, Context).bQuickWitArc);
        Context.NowMs = 5000;
        Context.bClock = false;
        bGood &= TestFalse(TEXT("Without the authority clock nothing is guessed"), LDHUD::Action(Slot, Context).bQuickWitArc);
        Context.bClock = true;
        Slot.QuickWitUntilMs = 0;
        bGood &= TestFalse(TEXT("The host slot itself (no cut) shows none"), LDHUD::Action(Slot, Context).bQuickWitArc);
        Slot.QuickWitUntilMs = 7000;
        Slot.Slot = LDHUD::EActionSlot::Dash;
        bGood &= TestFalse(TEXT("The dash never shows them"), LDHUD::Action(Slot, Context).bQuickWitArc);
    }
    // 手感火热: the gold ticks sit on the very measures the authority judges (65% of a flight's range on, a landing's inner
    // 40%, a self area's outer 70-100%); a locked skill draws none.
    {
        FLDDemoEffectDefinition Sweet;
        Sweet.RatioBp = 6500;
        Sweet.SecondaryRatioBp = 4000;
        Sweet.CostRatioBp = 7000;
        const LDHUD::FSweetSpotTicks Flight = LDHUD::SweetSpotTicks(ELDDemoTargetMode::DirectionProjectile, Sweet, 1000., 0.);
        bGood &= TestTrue(TEXT("A flight's band runs from 65% of its range to its end"),
            FMath::IsNearlyEqual(Flight.FlightFromCm, 650.) && FMath::IsNearlyEqual(Flight.FlightToCm, 1000.) && Flight.RingsCm.IsEmpty());
        bGood &= TestTrue(TEXT("The band's start is the first sweet measure"),
            LDCombatSourceRules::InSweetSpot(ELDDemoTargetMode::DirectionProjectile, 6500, false, Sweet.RatioBp, Sweet.SecondaryRatioBp, Sweet.CostRatioBp)
            && !LDCombatSourceRules::InSweetSpot(ELDDemoTargetMode::DirectionProjectile, 6499, false, Sweet.RatioBp, Sweet.SecondaryRatioBp, Sweet.CostRatioBp));
        const LDHUD::FSweetSpotTicks Landing = LDHUD::SweetSpotTicks(ELDDemoTargetMode::GroundPoint, Sweet, 900., 250.);
        bGood &= TestTrue(TEXT("A landing's bull's-eye is 40% of its radius"),
            Landing.RingsCm.Num() == 1 && FMath::IsNearlyEqual(Landing.RingsCm[0], 100.) && Landing.FlightToCm < 0.);
        const LDHUD::FSweetSpotTicks Area = LDHUD::SweetSpotTicks(ELDDemoTargetMode::Self, Sweet, 0., 300.);
        bGood &= TestTrue(TEXT("A self area's band runs from 70% of its radius to its rim"),
            Area.RingsCm.Num() == 2 && FMath::IsNearlyEqual(Area.RingsCm[0], 210.) && FMath::IsNearlyEqual(Area.RingsCm[1], 300.));
        bGood &= TestTrue(TEXT("A locked skill draws no tick"), LDHUD::SweetSpotTicks(ELDDemoTargetMode::Unit, Sweet, 600., 0.).IsEmpty());
        bGood &= TestTrue(TEXT("No range, no ticks"), LDHUD::SweetSpotTicks(ELDDemoTargetMode::DirectionProjectile, Sweet, 0., 0.).IsEmpty()
            && LDHUD::SweetSpotTicks(ELDDemoTargetMode::GroundPoint, Sweet, 900., 0.).IsEmpty());
    }
    // The worn card looks: on while their state lasts, off the instant it ends or breaks.
    {
        LDCombatSourceRules::FCardAuraFacts Facts;
        Facts.NowMs = 1000;
        Facts.MendRestP2 = 6500;
        Facts.MendUntilMs = 3500;
        bGood &= TestEqual(TEXT("A pending rest wears the jade ring"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(LDObservation::MendAura));
        Facts.NowMs = 3500;
        bGood &= TestEqual(TEXT("It ends with the window"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(0));
        Facts.NowMs = 1000;
        Facts.MendRestP2 = 0;
        bGood &= TestEqual(TEXT("A broken rest wears nothing"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(0));
        Facts.bJuggleHeld = true;
        Facts.bJuggleMoving = true;
        Facts.JuggleUntilMs = 1550;
        Facts.JuggleLateMs = 750;
        bGood &= TestEqual(TEXT("A lifted body wears the chase ring"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(LDObservation::ChaseRing));
        Facts.bJuggleMoving = false;
        bGood &= TestEqual(TEXT("A push that stopped early takes it off"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(0));
        Facts.bJuggleLanded = true;
        Facts.NowMs = 2300;
        bGood &= TestEqual(TEXT("Landed, it lasts the late window"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(LDObservation::ChaseRing));
        Facts.NowMs = 2301;
        bGood &= TestEqual(TEXT("Past the late window it is gone"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(0));
        Facts.NowMs = 1200;
        Facts.bJuggleMoving = true;
        Facts.bJuggleHeld = false;
        bGood &= TestEqual(TEXT("A spent or replaced mark wears nothing"), int32(LDCombatSourceRules::CardAuraFlags(Facts)), int32(0));
        for (const uint8 Bit : {uint8(LDObservation::MendAura), uint8(LDObservation::ChaseRing)})
        {
            const LDHitVfx::FCardAuraLook Look = LDHitVfx::CardAuraLookOf(Bit);
            bGood &= TestTrue(FString::Printf(TEXT("Cue bit %d has a worn look"), Bit), Look.System != LDSliceVfx::ESystem::Count && Look.Width > 0.f);
        }
        bGood &= TestTrue(TEXT("Their events leave the ring to the worn look"),
            LDHitVfx::CardFxLookOf(uint8(ELDObservedBodyHitFx::CardMend)).System == LDSliceVfx::ESystem::Count
            && LDHitVfx::CardFxLookOf(uint8(ELDObservedBodyHitFx::CardJuggle)).System == LDSliceVfx::ESystem::Count
            && LDHitVfx::CardFxLookOf(uint8(ELDObservedBodyHitFx::CardMendBreak)).System == LDSliceVfx::ESystem::ShardBurst
            && LDHitVfx::CardFxLookOf(uint8(ELDObservedBodyHitFx::CardJuggleBreak)).System == LDSliceVfx::ESystem::ShardBurst);
    }
    // 再给我来一下: two strokes crossing under the marked body, painted one after the other, both held to the mark's 4 s end.
    {
        const LDHitVfx::FCardFxLook Look = LDHitVfx::CardFxLookOf(uint8(ELDObservedBodyHitFx::CardRefreshMark));
        const FVector Feet(100., 200., 30.);
        const LDSliceVfx::FRecipe Cross = LDHitVfx::RefreshCrossOf(Feet, Look);
        bGood &= TestTrue(TEXT("The mark is a cross held 4 s"), Look.bCross && FMath::IsNearlyEqual(Look.Seconds, 4.f) && Cross.Layers.Num() == 2);
        if (Cross.Layers.Num() == 2)
        {
            for (const LDSliceVfx::FLayer& Stroke : Cross.Layers)
            {
                bGood &= TestTrue(TEXT("Each stroke lies on the floor across the feet"), Stroke.Place == LDSliceVfx::EPlace::GroundStrip
                    && ((Stroke.At + Stroke.End) * .5).Equals(Feet, .01) && FMath::IsNearlyEqual(float(FVector::Dist(Stroke.At, Stroke.End)), Look.Width, .01f));
                bGood &= TestTrue(TEXT("Both end at the mark's end"), FMath::IsNearlyEqual(Stroke.DelaySeconds + Stroke.Seconds, Look.Seconds));
            }
            const FVector A = (Cross.Layers[0].End - Cross.Layers[0].At).GetSafeNormal(), B = (Cross.Layers[1].End - Cross.Layers[1].At).GetSafeNormal();
            bGood &= TestTrue(TEXT("The strokes cross square"), FMath::IsNearlyZero(FVector::DotProduct(A, B), 1.e-4));
            bGood &= TestTrue(TEXT("The second is painted after the first"), Cross.Layers[1].DelaySeconds > Cross.Layers[0].DelaySeconds);
            bGood &= TestTrue(TEXT("Halfway through the mark the cross still shows"), LDSliceVfx::Evaluate(Cross.Layers[0], 2.f).bVisible
                && LDSliceVfx::Evaluate(Cross.Layers[1], 2.f).bVisible && LDSliceVfx::IsOver(Cross.Layers[0], Look.Seconds));
        }
        LDHitVfx::FCardFxLook Plain = Look;
        Plain.bCross = false;
        bGood &= TestTrue(TEXT("Another look paints no cross"), LDHitVfx::RefreshCrossOf(Feet, Plain).Layers.IsEmpty());
    }
    return bGood;
}

#endif
