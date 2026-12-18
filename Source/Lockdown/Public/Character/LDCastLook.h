#pragma once

#include "CoreMinimal.h"
#include "Vision/LDViewTypes.h"
#include "Development/LDDemoContentDefinitions.h"

struct FLDReleaseGeometry;

// The public look of one cast, layered like the crafted skill (docs/systems/VFX.md, AUDIO_AND_FEEL.md): its delivery picks
// the cast motion and the carrier, its elements tint it (the main element colours, the others accent), its payload adds the
// effect modules and its threat tier the weight of its warning and impact. Combat fills it from the composed release terms
// for every observer (FLDObservedCastView); the own client composes the same from its own build. Presentation keys on it,
// never on a card, recipe or ability id.
namespace LDCastLook
{
    // The payload modules of a release (FLDObservedCastView::Ops). Observers other than the caster get them only from the
    // authoritative release on; before it they read the threat marks and the tier.
    enum EOp : uint16
    {
        Knockback = 1 << 0, Pull = 1 << 1, Stun = 1 << 2, Slow = 1 << 3, Zone = 1 << 4, Obstacle = 1 << 5, Trap = 1 << 6,
        Shield = 1 << 7, Heal = 1 << 8, Swap = 1 << 9, Reflect = 1 << 10, Bounce = 1 << 11, Return = 1 << 12, Pierce = 1 << 13,
        Dash = 1 << 14, Buff = 1 << 15
    };
    // The counterplay marks public from the windup on (FLDObservedCastView::Threat): the release moves the bodies it hits at
    // least the displacement threshold (a push, a pull or a swap, never which), or controls them (a stun). A charged windup also has a visible tell.
    // Tactical: its slot is set to 战术专精 (no direct damage): every observer tints it the high-key cyan-white of a shield.
    // Commit (Phase 2C 重招): a heavy move (HeavyMoveOf) that holds its carrier's commitment window; CommitControl: its heavy
    // move is a hard control (its danger frame is crimson, else burnt orange).
    // Evolved (Phase 2E 二阶形态): the skill holds a second copy of a build card its recipe does not ask for; its look and sound
    // step up a tier (bigger release, gold accent, raised accent voice).
    enum EThreat : uint8 { Displace = 1, Control = 2, ChargeWindup = 4, Tactical = 8, Commit = 16, CommitControl = 32, Evolved = 64 };
    // The threat tier of a release: harmless, a strike, or a heavy one (docs/systems/VFX.md, threat tiers).
    enum class ETier : uint8 { None, Strike, Heavy };

    // Phase 2C 重招: a release with a commitment window (LDCombatSourceRules::ApplyCommitWindow). bControl: a hard control
    // (a stun or a centre stun it carries, a push or pull of at least CommitDisplaceCm, COMBAT.CommitDisplaceCm, a swap) or a
    // long grab (a tether); bAce: a 王牌·E release (its native empowerment) is heavy whatever it carries. The threshold is the
    // gameplay one, not the threat look's PRESENTATION.ThreatDisplaceCm (Review1-A). 配方豁免 (PO 2026-12): only the delivery's
    // own rows and the installed build cards decide it; a control or move a completed recipe added
    // (FLDDemoEffectDefinition::RecipeShareBp) never does, so a recipe never slows a quick Q/W into its carrier's window.
    struct FHeavyMove
    {
        bool bHeavy = false;
        bool bControl = false;
    };
    LOCKDOWN_API FHeavyMove HeavyMoveOf(const FLDDemoAbilityValues& Values, double CommitDisplaceCm, bool bAce);

    // The danger frame of a cast's windup (Phase 2C, docs/systems/VFX.md): only a heavy move (its Commit mark) draws thin
    // outlines and a scan line sweeping its inside with the windup, in two inks only (crimson for a hard control, burnt orange
    // otherwise: a 王牌·E without one), lifted LiftCm above the ground ink so it reads over element decals. Another body's frame
    // beyond FarCm of the local body dims to FarDim and its charge is muted unless its danger shape reaches the local body
    // (DangerNearCm below); the caster's own never dims.
    struct FDangerTerms
    {
        double FarCm = 0.;
        float FarDim = 1.f;
        double LiftCm = 0.;
    };
    LOCKDOWN_API FDangerTerms DangerTermsOf(const FLDDemoContentParameters& Parameters);
    struct FDangerFrame
    {
        bool bFrame = false;
        bool bControl = false;
        FLinearColor Ink = FLinearColor::Transparent;
        float Opacity = 1.f;
        double LiftCm = 0.;
        bool bMuted = false;
    };
    // P3-C 重招豁免: another body's frame dims and mutes only when its caster is beyond FarCm of the local body AND the local
    // hit body (its capsule) stands more than DangerNearCm clear of the release's actual danger shape (the signed distance, 0
    // inside or touching it): a heavy move whose circle, cone, line, flight band or charge path covers the local body, or
    // reaches within DangerNearCm of it, is never dimmed or muted however far its caster stands.
    constexpr double DangerNearCm = 150.;
    // The local hit body's radius when the caller has none (ALDCharacter's capsule).
    constexpr double LocalBodyRadiusCm = 28.;
    // The danger shape of a cast's windup on the ground plane, from the published release geometry (FLDObservedCastView:
    // P1-C FLDReleaseGeometry's radii, its caster's growth in them): a self area round the feet (ReachCm), a flight's or line's
    // band (ReachCm along the facing, WidthCm each side), a charge's path (the band at least the caster's body wide), a cone
    // (ReachCm, ConeHalfAngleRad either side of the facing), a ground landing (WidthCm round Landing; anywhere within ReachCm
    // while its landing is not public) and a locked target (only the locked observer, bLocksObserver: C-12's incoming lock).
    struct FDangerShape
    {
        ELDDemoTargetMode Mode = ELDDemoTargetMode::Self;
        FVector2D Origin = FVector2D::ZeroVector;
        FVector2D Forward = FVector2D(1., 0.);
        double ReachCm = 0.;
        double WidthCm = 0.;
        TOptional<FVector2D> Landing;
        double ConeHalfAngleRad = UE_DOUBLE_HALF_PI;
        bool bLocksObserver = false;
    };
    LOCKDOWN_API FDangerShape DangerShapeOf(const FLDObservedCastView& Cast, const FVector& CasterFeet, const FVector& Forward,
        const FVector* LandingCm = nullptr, bool bLocksObserver = false);
    // The signed distance (cm, never negative) from a body of BodyRadiusCm standing at BodyFeet to the shape: 0 inside or
    // touching it, else the gap between the body's edge and the shape's. A locked target's shape is unbounded
    // (TNumericLimits<double>::Max()) for every observer it does not lock; P4 A6: any shape built for its locked observer
    // (bLocksObserver, a C-12 incoming lock on the local body) is 0 whatever its delivery, so a far locked heavy move never mutes.
    LOCKDOWN_API double DangerClearanceCm(const FDangerShape& Shape, const FVector& BodyFeet, double BodyRadiusCm);
    // P4 A6: the one source of truth for bLocksObserver: the local observer's current frame lists a C-12 incoming lock from
    // the caster's unit handle (FLDWorldView::IncomingLocks, FLDObservedIncomingLock::SourceHandle).
    LOCKDOWN_API bool LocksObserver(const FLDWorldView& Frame, const FGuid& CasterHandle);
    // Without the shape's placement (only the caster's distance is known): the clearance to the widest place the release can
    // reach (its envelope round the caster), so a release that may cover the local body is never dimmed. A locked target is
    // judged by its caster's distance alone (the lock tells its own observer, C-12). Negative when CasterCm is unknown.
    LOCKDOWN_API double DangerEnvelopeClearanceCm(const FLDObservedCastView& Cast, double CasterCm, double BodyRadiusCm);
    // CasterCm: the local body's distance to the caster; ClearanceCm: its clearance to the danger shape (either negative when
    // unknown: an unknown caster distance never dims, an unknown clearance leaves the caster's distance alone to decide).
    struct FDangerProbe
    {
        double CasterCm = -1.;
        double ClearanceCm = -1.;
    };
    LOCKDOWN_API FDangerFrame DangerFrameOf(const FLDObservedCastView& Cast, bool bOwn, const FDangerProbe& Probe, const FDangerTerms& Terms);
    // ObserverCm: the local body's distance to the caster (negative when unknown: no dimming); the clearance is the release's
    // envelope (DangerEnvelopeClearanceCm with LocalBodyRadiusCm).
    LOCKDOWN_API FDangerFrame DangerFrameOf(const FLDObservedCastView& Cast, bool bOwn, double ObserverCm, const FDangerTerms& Terms);
    LOCKDOWN_API FLinearColor CrimsonInk();
    LOCKDOWN_API FLinearColor BurntOrangeInk();

    // The caster's side of the threat tier: its stats, its level's base max HP and the content's thresholds.
    struct FThreatTerms
    {
        int64 ADP2 = 0;
        int64 APP2 = 0;
        int64 ResistP2 = 0;
        // STAT.MaxHP.Base + STAT.MaxHP.PerLevel x (level - 1): the damage share's denominator; 0 leaves damage out of the tier.
        int64 ReferenceHPP2 = 0;
        int64 HeavyDamageBp = 0;
        int64 AreaDamageBp = 0;
        double WideAreaRadiusCm = 0.;
        double DisplaceCm = 0.;
        // COMBAT.CommitDisplaceCm: the push or pull that makes a heavy move (its Commit marks), apart from the look's DisplaceCm.
        double CommitDisplaceCm = 0.;
    };
    // The terms of a caster at Level with these total stats (content parameters PRESENTATION.Threat*).
    LOCKDOWN_API FThreatTerms ThreatTermsOf(const FLDDemoContentParameters& Parameters, int32 Level, int64 ADP2, int64 APP2,
        int64 ResistP2);
    // One release's damage to a single target before resistances, crits and factors: its damage packages, its zone's pulses,
    // its share-of-health damage (of the reference HP, to its cap) and its bleed ticks.
    LOCKDOWN_API int64 ThreatDamageP2(const FLDDemoAbilityValues& Values, const FThreatTerms& Terms);

    // The element an effect operation applies (None for every other operation).
    LOCKDOWN_API ELDDemoElement ElementOf(ELDDemoEffectOp Op);
    // The module an effect operation adds (0 for an operation without a world look).
    LOCKDOWN_API uint16 ModuleOf(ELDDemoEffectOp Op);
    // The main build card among a crafted skill's cards (one entry per copy): the most copies, ties to the lowest native id;
    // null without a build card.
    LOCKDOWN_API const FLDDemoCardDefinition* MainCard(TConstArrayView<const FLDDemoCardDefinition*> Cards);
    // The public elements of a crafted skill (LDObservation::MainElementOf packing): every element its build cards apply;
    // the main one is the main card's lowest element, else the lowest of them all.
    LOCKDOWN_API uint8 ElementsOf(TConstArrayView<const FLDDemoCardDefinition*> Cards);
    // Whether a packed elements byte carries Element (as main or accent).
    LOCKDOWN_API bool Carries(uint8 Packed, ELDDemoElement Element);
    // The accent elements of a packed byte, in element order.
    LOCKDOWN_API TArray<ELDDemoElement, TInlineAllocator<5>> Accents(uint8 Packed);
    inline ELDDemoElement MainElement(uint8 Packed) { return static_cast<ELDDemoElement>(LDObservation::MainElementOf(Packed)); }

    // The look of one release from its composed terms (AreaBp: the reshapes' area multiplier), the build cards on it and the
    // caster's threat terms; bTactical marks a 战术专精 slot's release (EThreat::Tactical), bAce a 王牌·E release (a heavy move),
    // bEvolved a skill in its 二阶形态 (EThreat::Evolved, LDSkillCraft::SkillEvolved).
    LOCKDOWN_API FLDObservedCastView Compose(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values, int64 AreaBp,
        TConstArrayView<const FLDDemoCardDefinition*> Cards, const FThreatTerms& Threat, TOptional<double> EffectiveFlightRangeCm = {},
        bool bTactical = false, bool bAce = false, bool bEvolved = false);
    // P1-C 单一权威几何: the same look with the release's true radii (the authority's FLDReleaseGeometry, its caster's growth
    // in it): a self cast's ReachCm is its self area, a landing's WidthCm its impact and a flight's WidthCm its half width.
    LOCKDOWN_API FLDObservedCastView ComposeWithRadii(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values,
        const FLDReleaseGeometry& Geometry, TConstArrayView<const FLDDemoCardDefinition*> Cards, const FThreatTerms& Threat,
        TOptional<double> EffectiveFlightRangeCm = {}, bool bTactical = false, bool bAce = false, bool bEvolved = false);
    // The look another observer may read at NowMs of a cast released at ReleaseAtMs: the modules wait for the release.
    inline FLDObservedCastView PublicAt(FLDObservedCastView Cast, int64 NowMs, int64 ReleaseAtMs)
    {
        if (NowMs < ReleaseAtMs) { Cast.Ops = 0; }
        return Cast;
    }

    inline bool IsCast(const FLDObservedCastView& Cast) { return Cast.Delivery != 0; }
    inline ELDDemoTargetMode Delivery(const FLDObservedCastView& Cast) { return static_cast<ELDDemoTargetMode>(Cast.Delivery - 1); }
    inline ETier TierOf(const FLDObservedCastView& Cast) { return static_cast<ETier>(Cast.Tier); }
    inline bool Has(const FLDObservedCastView& Cast, EOp Op) { return (Cast.Ops & Op) != 0; }
    inline bool Marks(const FLDObservedCastView& Cast, EThreat Mark) { return (Cast.Threat & Mark) != 0; }
}
