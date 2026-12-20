#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "Blueprint/UserWidget.h"
#include "AI/LDCampThreat.h"
#include "LDWorldLabels.generated.h"
struct FLDObservedUnitView;
struct FLDOwnerState;
struct FLDCombatOwnerView;
struct FLDDemoContentDefinitions;
class FLDDemoContentSnapshot;
class ALDPlayerController;
namespace LDAimDecal { struct FMark; }

// Overhead labels of currently visible units (APP_SPEC 7). A contender always shows its public roster name in its seat
// ink, and a camp member its approved display name (only while targeted or under the pointer; the Boss and the dealer
// always) in white (the Boss red). Under the name sits a compact health bar with a hexagon badge left of it: a contender's
// level rimmed in its seat ink, a camp member's recommended level rimmed and figured in the own verdict (LDCampThreat); above the
// name the unit's public statuses in one row of marks.
//
// One visual language for every world label (S4):
// - Bare text is only ever a unit's name. Every other word over the field sits on a backdrop (a chip, a tile, a plate).
// - A status is a dark square tile (its picture, else its name's first character); its edge says what it does to its
//   bearer: green helps, red hurts, white controls (colour blind: blue, orange, white). A held element is the same mark
//   as a disc in the element's ink. A held milestone top tier is a tile with a gold edge.
// - A timed status shows its time left as a ring over its tile and its stacks as a corner figure.
// - A hard control also gets the white chip (its name) and the white bar of its time over the health bar.
// - A unit's cast in its windup reads as a bar under its bars with the cast's name (never a floating name); 免疫 / 抵抗
//   is a pale tag right of the bar while recent (never a repeated float).
// - Order in the row: control, hurts, helps, milestones. Outside the current target and the unit under the pointer a
//   row shows at most UnfocusedStatusMax marks, the last one a grey "+N" for the rest (key states never fold, P3-B); the own
//   body and the focused unit show every mark.
// - Labels never stack upward without bound: a crowd folds its supporting bodies in place (CrowdLOD) and any overlap left is
//   resolved by a small rigid nudge with a leader line (CrowdNudge).
// - Map objectives are wide plates with a filled glyph block, high over their site: never a unit mark.
namespace LDWorldLabels
{
    // What a status mark's edge says (the order is the row's priority).
    enum class EStatusTone : uint8 { Control, Hurts, Helps, Milestone, Overflow };
    // A hard control is Control, a status that helps its bearer Helps, any other Hurts.
    LOCKDOWN_API EStatusTone StatusTone(uint8 StatusId);
    // The edge ink of a tone (colour blind: helps blue, hurts orange).
    LOCKDOWN_API FLinearColor ToneEdge(EStatusTone Tone,bool bColorblind);
    // An element status drawn as a disc: its glyph and ink; false for any other status.
    LOCKDOWN_API bool ElementDisc(uint8 StatusId,FString& OutGlyph,FLinearColor& OutInk);
    constexpr int32 UnfocusedStatusMax=4;
    // The visible runs of a ground ring cut under bodies, kept between frames: reused while the camera, the ring and every
    // occluder's bounds stay in the same 2 cm cells (the cut only depends on the rays from the camera to the ring).
    // Whether the triangle A B C meets Box (separating axes, a hair conservative): a ring's cut under bodies only consults
    // a body whose bounds meet some triangle of the camera and two neighbouring ring points, since every ray it casts lies
    // in one of them.
    LOCKDOWN_API bool TriangleTouchesBox(const FBox& Box,const FVector& A,const FVector& B,const FVector& C);
    struct FRingOcclusionCache
    {
        struct FEntry
        {
            TArray<int64> Key;
            TArray<TArray<FVector>> Runs;
            uint64 Frame=0;
        };
        TArray<FEntry> Entries;
    };
    struct FLabel
    {
        // One public status as shown: its text and its definition, so it can be drawn in that status's marker colour.
        struct FStatusPart
        {
            FString Text;
            uint8 StatusId=0;
            FString IconId;      // the approved picture; empty paints the glyph
            FString Glyph;       // the name's first character
            bool bPositive=true; // the rim: green helps its bearer, red hurts
            EStatusTone Tone=EStatusTone::Helps;
            bool bElement=false; // an element held: painted as a disc in ElementInk
            FLinearColor ElementInk=FLinearColor::White;
            uint8 Stacks=1;
            // A contender's held milestone top tier (its stat's vector glyph, LDRingPaint::StatGlyph, on a gold rim), shown
            // after the statuses; StatId names the stat.
            bool bMilestone=false;
            FName StatId;
            // P3-B: a key consequence state (a hard control, 架招 Braced, 免控 / 站稳 / 急眼了): never folded into "+N" nor
            // hidden on a crowd's folded bar (LDWorldLabels::CrowdStatusOrder).
            bool bKey=false;
        };
        FString Name;          // empty when the public roster does not list the contender: never invented
        FString Status;        // public statuses as on the target card, without its prefix; empty when there are none
        TArray<FStatusPart> StatusParts;  // the parts Status joins with " · ", in the same order
        bool bContender=false;
        bool bPeaceful=false;  // a contender the viewer cannot attack now: its bar is not the hostile red
        uint8 Presentation=0;  // contender identity tint key; 0 for camp members
        uint8 CreatureId=0;    // camp member definition; 0 for contenders
        int8 CampTier=-1;      // camp member tier (ELDDemoCampTier); -1 for contenders, the dealer and unknown definitions
        int8 CampStage=-1;     // camp member growth stage read from its health (LDHUD::CampStageOf); -1 when unknown
        uint8 Level=0;         // contender level; 0 for camp members, which have none
        bool bHealth=false;    // false without a known maximum or with a malformed current: no bar, never an empty one
        float HealthFraction=0.f;  // current over maximum, clamped to 0..1
        float MaxHealth=0.f;       // the maximum in whole HP, for the bar's 100/1000 HP ticks (how tanky the unit is)
        FGuid Handle;              // this visibility interval of the unit, for the bar's damage trail
        bool bShield=false;    // the unit has the public shield status
        float ShieldFraction=0.f;  // the live shield over the maximum HP (quantized, 0..1): the bar's shield segment
        int64 ControlRemainingMs=0;  // the longest public hard control left on the unit; 0 = none
    };
    // SC-07 subset for a label: name, level, HP fraction, shield presence and public statuses; never momentum, skills or
    // cooldowns. A remaining time counts from the frame's own authority sample and rounds up to a
    // tenth, the same text as the target card.
    LOCKDOWN_API FLabel Build(const FLDObservedUnitView& Unit,const FString& RosterName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec);
    // The short windows a body shows with no status of their own (ST-01: 免控 while its control immunity lasts, 站稳 while
    // it ignores pushes; the C-10 prototype's 急眼了), from its cue flags, as helping marks.
    LOCKDOWN_API TArray<FLabel::FStatusPart> CueParts(uint16 CueFlags);
    // 吨位碾压 (Phase 2E): whether the card's holder (bHolder) presses Unit now: its authorized health share stands below the
    // holder's own (OwnHpP2 / OwnMaxP2, LDCombatSourceRules::HealthShareLeads, the authority's own test). Never without a
    // known maximum on either side.
    LOCKDOWN_API bool PressesHealth(bool bHolder,int64 OwnHpP2,int64 OwnMaxP2,const FLDObservedUnitView& Unit);
    // The parts a row paints, as indices in priority order (EStatusTone, ties in their own order): every one when Max <= 0
    // or they fit, else the first Max - 1 with OutHidden the number left out, which one more mark ("+N") stands for.
    LOCKDOWN_API TArray<int32> ShownStatusOrder(TConstArrayView<FLabel::FStatusPart> Parts,int32 Max,int32& OutHidden);

    // P3-B CrowdLOD (PO 2026-12-16): no unbounded stacking of overhead labels; every bar stays rigidly on its own body.
    // Sizes are in the label layer's local units (the 1080p reference the DPI scale keeps). When at least CrowdMinContenders
    // bar-carrying units' anchors (Phase 4 A4: contenders, camp monsters and the Boss alike, CountsInCrowd; the own body's
    // among them) stand within CrowdRadiusPx of one another, each one outside the focus layer (the own body, the hovered or
    // locked target, an emblem / bomb carrier, anyone in a heavy windup) folds in place to a FoldedBarWidth x
    // FoldedBarHeight health/shield bar with (a contender's) seat diamond on the left and a FoldedControlLineHeight white
    // hard-control line on top (no name, no momentum bar, no secondary marks; key states stay).
    // Hovering a folded body makes it the focus, so it expands in place at once. A label folded last frame keeps folding
    // while its crowd stays within CrowdRadiusPx * CrowdExitScale (hysteresis).
    constexpr float CrowdRadiusPx=160.f;
    constexpr int32 CrowdMinContenders=3;
    constexpr float CrowdExitScale=1.15f;
    constexpr float FoldedBarWidth=96.f,FoldedBarHeight=8.f,FoldedControlLineHeight=3.f,FoldedDiamondSide=8.f;
    struct FCrowdMember
    {
        FVector2f Anchor=FVector2f::ZeroVector;
        bool bFocus=false;
        bool bWasFolded=false;
    };
    // One flag per member: true where it folds.
    LOCKDOWN_API TArray<bool> CrowdFold(TConstArrayView<FCrowdMember> Members,float RadiusPx=CrowdRadiusPx);

    // HUD motion batch 3 (加强, PO 2026-12-19): how a unit's label comes, goes and folds, in local UI seconds. Paint only: the
    // layout, the crowd's placement and every hit test use the settled label. A label rises LabelRisePx into place and lands
    // with LDHudFx::Arrive while it fades in, and its health fills from empty after LabelFillDelaySeconds; a unit that leaves
    // sight (not killed: that is DeathDropSeconds) leaves its bar where it last stood, sinking LabelSinkPx and shrinking to
    // LabelLeaveScale as it fades. Folding and unfolding take FoldSeconds (ease in-out), each label FoldStepSeconds after the
    // one nearer the focus; a contender's seat diamond rings once (a thin burst) as it grows.
    constexpr double LabelEnterSeconds=LDMotionTokens::Roll,LabelLeaveSeconds=LDMotionTokens::Settle,LabelFillDelaySeconds=LDMotionTokens::StaggerSlot,LabelFillSeconds=LDMotionTokens::Settle;
    constexpr float LabelRisePx=22.f,LabelSinkPx=14.f,LabelLeaveScale=.92f;
    constexpr double FoldSeconds=LDMotionTokens::Settle,FoldStepSeconds=LDMotionTokens::StaggerStep,FoldBurstDelaySeconds=.12,FoldBurstSeconds=LDMotionTokens::Burst;
    struct FLabelEnter
    {
        float Opacity=1.f;
        // How far under its place it is drawn (px; negative while it overshoots upward).
        float DropPx=0.f;
        // The share of its health the bar shows.
        float Fill=1.f;
    };
    // Age: seconds since the unit came into sight; at rest from LabelEnterSeconds (and before any arrival, Age < 0).
    LOCKDOWN_API FLabelEnter LabelEnter(double Age);
    struct FLabelLeave
    {
        float Opacity=0.f;
        float SinkPx=0.f;
        float Scale=1.f;
    };
    // Age: seconds since the unit left sight; nothing (Opacity 0) from LabelLeaveSeconds.
    LOCKDOWN_API FLabelLeave LabelLeave(double Age);
    // One label's fold, between frames: Share is 0 open .. 1 folded. Aim changes the target; a reversal starts from where the
    // share stands, so nothing jumps.
    struct LOCKDOWN_API FLabelFold
    {
        bool bFolded=false;
        double At=-10.;
        float From=0.f;
        float Share(double Now) const;
        // Moves towards bFold from Now+Delay; returns true when the target changed.
        bool Aim(bool bFold,double Now,double Delay);
        // At once (the focus layer, a label first seen).
        void Snap(bool bFold){bFolded=bFold;From=bFold?1.f:0.f;At=-10.;}
        // The diamond's ring is out (its age >= 0 and < FoldBurstSeconds); < 0 otherwise.
        double BurstAge(double Now) const;
    };
    // The order each changing label moves in: by its anchor's distance to the nearest focus anchor (the own body, the target),
    // nearest first; without a focus by distance to the changing labels' middle. Returns each anchor's rank (0, 1, ...).
    LOCKDOWN_API TArray<int32> FoldRanks(TConstArrayView<FVector2f> Anchors,TConstArrayView<FVector2f> Focus);
    // Phase 4 A4: whether a label is a crowd member: every visible unit with a bar (contender, camp monster, Boss); a public
    // service plate or a bar-less label never is.
    LOCKDOWN_API bool CountsInCrowd(const FLabel& Label,bool bPublicService);
    // A label that still overlaps placed ones resolves it only by a rigid offset of at most NudgeMaxXPx sideways and
    // NudgeMaxYPx up or down (upward preferred), the offset that leaves the least overlap for the shortest move; a short
    // leader line then runs back to the head. Held (the last frame's offset of this label, null for none) is kept while it
    // is within NudgeHysteresisPx of the best choice, so a crowd never jitters. The result never leaves those bounds.
    constexpr float NudgeMaxXPx=12.f,NudgeMaxYPx=14.f,NudgeHysteresisPx=4.f;
    LOCKDOWN_API FVector2f CrowdNudge(const FSlateRect& Rect,TConstArrayView<FSlateRect> Placed,const FVector2f* Held);
    // Phase 4 A4: HUD chrome never pushes a bar off its body. A focus-layer label that would meet a HUD reserved area (or the
    // open build ring) tries only rigid offsets inside NudgeMaxXPx / NudgeMaxYPx of its head anchor (MeetsChrome(Offset)
    // tells whether the label so moved still meets chrome), the cheapest clear one with upward preferred; when none clears
    // it stays on its body and fades to ChromeFadeOpacity instead of moving further.
    constexpr float ChromeFadeOpacity=.35f;
    struct FChromeStep
    {
        FVector2f Offset=FVector2f::ZeroVector;
        bool bFade=false;
    };
    LOCKDOWN_API FChromeStep ChromeStep(TFunctionRef<bool(const FVector2f&)> MeetsChrome);
    // A label's whole rigid offset from its head anchor: the chrome step and the crowd nudge together, clamped to the bounds.
    LOCKDOWN_API FVector2f RigidOffset(const FVector2f& Chrome,const FVector2f& Crowd);
    // The marks a row paints (indices, priority order like ShownStatusOrder). Folded: its key states only (OutHidden 0).
    // Otherwise every key state stays and the rest fill the budget (Max <= 0: no budget) with one "+N" for what is left.
    LOCKDOWN_API TArray<int32> CrowdStatusOrder(TConstArrayView<FLabel::FStatusPart> Parts,int32 Max,bool bFolded,int32& OutHidden);

    struct FOwnBars
    {
        bool bVisible=false;
        float Health=0,Shield=0,Momentum=0;
        bool bMomentum=false;
    };
    // Bars over the local owner's own body, from this controller's own combat projection only and behind the HUD band's
    // gate: the current public match, this life, alive, with a body and a known health maximum. The shield continues after the
    // health fill and, when both exceed the bar, the two share it in proportion; momentum is omitted without a known maximum.
    // The widget also requires the owner's pawn, which anchors the bars.
    LOCKDOWN_API FOwnBars OwnBars(const FLDOwnerState& Own,uint32 PublicGeneration,const FLDCombatOwnerView& Combat);

    // The own status icons' squares over the own bars, LoL-style: PerRow squares of Side a row with Gap between, each row
    // centred on CentreX; the first row's bottom edge rests on Bottom and further rows stack upward. In status order.
    LOCKDOWN_API TArray<FSlateRect> OwnStatusIconRects(int32 Count,float CentreX,float Bottom,float Side,float Gap,int32 PerRow);

    // #328 §1.2: LoL-style health tick marks: half-height minor ticks and full-height 2px major dividers at the step and
    // heavy interval of LDHUDStyle::HealthTicks for the bar's span and width.
    struct FBarTick
    {
        float X=0.f;
        bool bMajor=false;
    };
    LOCKDOWN_API void BuildHealthTicks(int64 MaxHPP2,int64 CurrentHPP2,int64 ShieldP2,float BarWidth,TArray<FBarTick>& OutTicks);

    // #328 §1.3-§1.4: per-unit local presentation state for 120ms white damage trail hold + 2.4x MaxHP/s smooth decay,
    // the heal flash, the bar shake (heavier from 18% MaxHP or a crit), and 240ms 6-shard shield shatter.
    struct FBarTrailState
    {
        bool bPrimed=false;
        int64 PreviousHPP2=0;
        double TrailHPP2=0.;
        int64 PreviousShieldP2=0;
        int64 HealFromHPP2=0,HealToHPP2=0;
        double LastUpdateSec=0.;
        double LastDamagedAtSec=-10.;
        double LastHealedAtSec=-10.;
        double LastShakeAtSec=-10.;
        double LastShieldBreakAtSec=-10.;
        float ShieldBreakFraction=0.f;
        FGuid LastHitId;
        // The last shake's reach: 4 for a heavy hit (its rim flashes white too), 3 for any other loss worth a shake.
        float ShakePx=0.f;
        double LastShieldHitAtSec=-10.;
        double LastShieldGainAtSec=-10.;
        // A shield that ran out without a hit: its run fades from here instead of breaking.
        double LastShieldEndAtSec=-10.;
        int64 ShieldEndP2=0;
    };
    constexpr double BarShakeSeconds=.15,HealLeadSeconds=.35,ShieldFadeSeconds=.25;
    // A loss of at least this share of the maximum shakes the bar, so damage-over-time ticks only light its cut edge.
    constexpr int64 BarShakeMinPercent=3;
    // A shield gone this soon after a hit on it or on the health was broken; otherwise it ran out.
    constexpr double ShieldBreakWindowSeconds=.4;
    LOCKDOWN_API void AdvanceBarTrail(FBarTrailState& State,int64 CurrentHPP2,int64 MaxHPP2,int64 CurrentShieldP2,
        uint8 HitFlags,const FGuid& HitId,double NowSec);

    // P1-D 免控霸体: the accent frame round a world health bar, in priority: Immune (a gilded frame with a gold halo, wider,
    // while the body holds its control immunity, LDObservation::HoldsControlImmunity of its cue flags or the own flags),
    // Boss (the Boss's tier frame), Target (a rival contender in focus or carrying the emblem); None otherwise.
    enum class EBarFrame : uint8 { None, Immune, Boss, Target };
    LOCKDOWN_API EBarFrame BarFrameOf(uint16 CueFlags,bool bBoss,bool bTargetFrame);
    inline const FLinearColor ImmuneFrameInk=FLinearColor(1.f,.80f,.22f);
    inline const FLinearColor ImmuneFrameGlow=FLinearColor(1.f,.72f,.12f,.55f);
    constexpr float ImmuneFrameWidth=2.f;

    // A status ring's span: the view carries only a status's end instant, so the time left when an end is first seen is
    // the full ring and a later end (a refresh) restarts it; an earlier end keeps the span. Returns the remaining share
    // in [0,1]. Presentation only: a status first seen part-way starts full.
    struct FRingSpan
    {
        int64 ExpiresAtMs=0;
        int64 SpanMs=0;
    };
    LOCKDOWN_API float RingFraction(FRingSpan& Span,int64 ExpiresAtMs,int64 NowMs);
    // How long a 免疫 / 抵抗 tag stays beside a bar after the newest such event (local presentation, seconds).
    constexpr double BodyTagSeconds=1.5;

    // Whether a windup shown in the last frame was cut off: the next frame shows no cast although the release was still
    // ahead. A released cast keeps its cue LDCombatCues::ReleaseHoldMs, so frames no further apart than that always tell the
    // two apart; a wider gap tells nothing and answers false. Times are on the authority sample scale (seconds).
    LOCKDOWN_API bool CastCutOff(bool bWasWindup,double ImpactAtSec,double LastSampledSec,bool bStillCast,double SampledSec);
    constexpr double CastBreakSeconds=LDMotionTokens::Settle;

    // The ground marks the aim decals carry beside the aim preview (docs/systems/VISION_AND_UI.md, aim preview): the local body's
    // windup area and corridor layers (brightening with the windup), the landings of its own shots in flight, every visible cone
    // warning (own or not), the own feet's ring and a living Boss's two gold rings; and the threats other players warn of
    // (FMark::bThreat, closing with Progress): every presented body's windup areas and corridors, every visible landing of a
    // shot not the local player's, and a lock on the local body (under its feet, closing with its caster's windup). While the
    // aim decals are live the ground and label passes draw no lines for these (a hand-anchored windup mark and a heavy move's
    // danger frame stay lines).
    LOCKDOWN_API void CollectOwnGroundMarks(const ALDPlayerController& PC,const FLDDemoContentDefinitions* Content,TArray<LDAimDecal::FMark>& Out);
    // Dev (the aim capture's warning shots): the local body's own windup and landings are laid as the threats other players
    // see of them, through the same marks.
    LOCKDOWN_API extern bool bDevOwnAsThreat;

    // The motion of one status mark over a body: it pops in when its status starts, knocks when its stacks rise, blinks over
    // its last MarkBlinkSeconds and shrinks away where it last stood. A body first seen shows its marks at rest.
    constexpr double MarkPopSeconds=LDMotionTokens::Knock,MarkKnockSeconds=LDMotionTokens::Land,MarkLeaveSeconds=LDMotionTokens::Enter,MarkBlinkSeconds=2.;
    struct FMarkMotion
    {
        // What the mark showed when it started, for painting it while it leaves.
        FLabel::FStatusPart Part;
        double BornAt=-10.;
        double KnockAt=-10.;
        uint8 Stacks=1;
        // Where the last paint drew it, from its label's anchor; Side 0: it was not drawn (folded, or in a "+N").
        FVector2f Offset=FVector2f::ZeroVector;
        float Side=0.f;
    };
    struct FMarkKey
    {
        uint32 Key=0;
        uint8 Stacks=1;
        const FLabel::FStatusPart* Part=nullptr;
    };
    struct FMarkTrack
    {
        bool bPrimed=false;
        TMap<uint32,FMarkMotion> Held;
        TArray<TPair<FMarkMotion,double>> Leaving;
    };
    // A status by its id, anything without one (a cue window, a milestone) by its text.
    LOCKDOWN_API uint32 MarkKeyOf(uint8 StatusId,const FString& Text);
    // Keys: every mark the body holds now, drawn or not.
    LOCKDOWN_API void AdvanceMarks(FMarkTrack& Track,TConstArrayView<FMarkKey> Keys,double NowSec);
    LOCKDOWN_API float MarkScale(const FMarkMotion& Motion,double NowSec);
    // The opacity of a mark with LeftSec to go and the share Remaining of its ring: blinking near its end, except for a
    // status too short for that to say anything.
    LOCKDOWN_API float MarkBlink(float Remaining,float LeftSec,double NowSec);

    // A newly chosen target: four brackets close on its body over TargetCloseSeconds and are gone after TargetShowSeconds.
    constexpr double TargetCloseSeconds=LDMotionTokens::Land,TargetShowSeconds=.72;
    constexpr float TargetGapFrom=46.f,TargetGapTo=4.f;
    // How long the bar of a unit killed in sight takes to drop away.
    constexpr double DeathDropSeconds=LDMotionTokens::Roll;

    struct FOcclusionSample
    {
        double LastCheckedSec=-10.;
        bool bOccluded=false;
    };
    constexpr double OcclusionTraceIntervalSec=0.07;
    LOCKDOWN_API bool ShouldRefreshOcclusion(double LastCheckedSec,double NowSec,double IntervalSec=OcclusionTraceIntervalSec);
    LOCKDOWN_API bool ComputeSilhouetteBounds(const FVector2f& HeadPx,const FVector2f& FootPx,float HalfWidthPx,FSlateRect& OutRect);
    LOCKDOWN_API bool IsChestOccludedByStaticWorld(const UWorld& World,const FVector& CameraLocation,
        const FVector& PresentedFeet,const AActor* IgnoredBody=nullptr);

    // Off-screen edge marks (every active public contest target): their arrows' screen angles (radians, any turn) spread so
    // neighbours round the screen's middle stand at least MinGap apart (clamped to an even share of the turn when they cannot
    // all fit). Order round the circle is kept; a cluster spreads evenly round its own mean and marks already clear do not
    // move. Returned in input order, each in (-PI, PI].
    constexpr float EdgeMarkMinGapRad=UE_PI/15.f;
    LOCKDOWN_API TArray<float> SpreadEdgeAngles(TConstArrayView<float> Angles,float MinGap=EdgeMarkMinGapRad);

    // B3: the own body stepping within PeddlerGreetCm of the peddler greets once (its [贩] name pops and a green sheen
    // crosses it); it may greet again only after stepping beyond PeddlerLeaveCm. Returns true on the step in.
    constexpr double PeddlerGreetCm=600.,PeddlerLeaveCm=720.,PeddlerGreetSeconds=.55;
    LOCKDOWN_API bool GreetPeddler(bool& bNear,double DistanceCm);
    // The pop of the greeted name, 1 at rest.
    LOCKDOWN_API float PeddlerGreetScale(double Age);
    // B3: the living Boss's dark-gold ring under its feet breathes once every BossPulseSeconds: radius share (0..1 of its swell)
    // and opacity at Seconds.
    constexpr double BossPulseSeconds=1.6;
    constexpr double BossRingCm=150.,BossRingSwellCm=40.;
    LOCKDOWN_API FVector2f BossPulse(double Seconds);
}

// Full-viewport layer under the HUD that is never hit-tested or focused; ULDUIRoot shows it exactly while the in-match
// HUD is shown. Every paint reads the owner's current frame of this match and life and labels only units presented
// right now; a dead, stale or foreign frame labels nothing and no unit is remembered between frames. The own body's
// bars and level badge read only this controller's own projections, so they show even with no other unit
// in sight.
UCLASS()
class LOCKDOWN_API ULDWorldLabels : public UUserWidget
{
    GENERATED_BODY()
public:
    // The field site plates and edge marks the last paint drew, in this full-viewport layer's local units. The floating
    // feedback layer above (same canvas, painted after this one) steps its lines off them like off the HUD chrome.
    const TArray<FBox2D>& DrawnSitePlates() const { return SitePlates; }
    // Where the last paint ended each drawn health bar row on the right (after its tags), at the bar's vertical middle, in
    // the same local units: a visible unit's by its handle, the own body's apart. The feedback layer pins a unit's merged
    // reaction name there.
    bool DrawnBarEnd(const FGuid& Handle,FVector2f& OutAt) const;
    bool DrawnOwnBarEnd(FVector2f& OutAt) const { OutAt=OwnBarEnd; return bOwnBarEnd; }
protected:
    virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override;
private:
    mutable TArray<FBox2D> SitePlates;
    mutable TMap<FGuid,FVector2f> BarEnds;
    mutable FVector2f OwnBarEnd=FVector2f::ZeroVector;
    mutable bool bOwnBarEnd=false;
    // The last 免疫 / 抵抗 body event of each unit in sight (LDObservation::EBodyEvent) and its authority instant (s): its
    // tag stays beside the bar for LDWorldLabels::BodyTagSeconds after the newest one.
    struct FBodyTag
    {
        uint8 Event=0;
        double AtSec=0.;
    };
    mutable TMap<FGuid,FBodyTag> BodyTags;
    // The remaining-time rings of the statuses on the units in sight, by handle and status (LDWorldLabels::RingFraction).
    mutable TMap<FGuid,TMap<uint8,LDWorldLabels::FRingSpan>> UnitStatusRings;
    // Approved public definitions used only for display names; loaded once per widget like the HUD's.
    TSharedPtr<const FLDDemoContentSnapshot> DisplayContent;
    bool bDisplayContentTried=false;
    // The own verdict of each camp species and stage (a camp member's level badge colour).
    mutable FLDCampThreatCache CampThreat;
    mutable LDWorldLabels::FBarTrailState OwnTrail;
    mutable uint32 OwnTrailMatch=0,OwnTrailLife=0;
    // The own level the badge last showed and when it last rose in this match (local seconds).
    mutable uint32 OwnLevelMatch=0;
    mutable uint8 OwnLevelSeen=0;
    mutable double OwnLevelAt=-1.;
    // The own cast bar's last share (-1: none shown), its ink, when it last showed (local seconds), and the authority's latest
    // skill release it has seen (FLDCombatCueFacts::ReleasedAtMs) for the life it read it in: a new release while the bar was up
    // flashes it (OwnCastReleasedAt). ForgetUnits and a new life clear them.
    mutable float OwnCastShare=-1.f;
    mutable FLinearColor OwnCastInk=FLinearColor::White;
    mutable double OwnCastReleasedAt=-1.;
    mutable double OwnCastBarAt=-1.;
    mutable int64 OwnCastReleaseSeen=0;
    mutable uint32 OwnCastMatch=0,OwnCastLife=0;
    // B3: the peddler greeting (LDWorldLabels::GreetPeddler).
    mutable bool bPeddlerNear=false;
    mutable double PeddlerGreetAt=-1.;
    mutable TMap<FGuid,LDWorldLabels::FBarTrailState> UnitTrails;
    mutable LDWorldLabels::FOcclusionSample OwnOcclusion;
    mutable TMap<FGuid,LDWorldLabels::FOcclusionSample> UnitOcclusions;
    mutable LDWorldLabels::FRingOcclusionCache RingOcclusion;
    // The pictures of the status icons in sight, kept alive while painted.
    UPROPERTY(Transient) mutable TMap<FString,TObjectPtr<UTexture2D>> StatusTextures;
    mutable TMap<FString,FSlateBrush> StatusBrushes;
    // P3-B CrowdLOD hysteresis: the handles folded last paint and each label's last nudge (LDWorldLabels::CrowdNudge).
    mutable TSet<FGuid> CrowdFolded;
    mutable TMap<FGuid,FVector2f> CrowdNudges;
    // The windup each unit in sight was last seen in, and when one was cut off (local seconds; LDWorldLabels::CastCutOff).
    struct FCastWatch
    {
        bool bWindup=false;
        double ImpactAtSec=0.;
        double SampledSec=-1.;
        float Frac=0.f;
        FString Name;
        double BrokenAt=-1.;
    };
    mutable TMap<FGuid,FCastWatch> UnitCasts;
    mutable TMap<FGuid,LDWorldLabels::FMarkTrack> UnitMarks;
    mutable LDWorldLabels::FMarkTrack OwnMarkTrack;
    // The target (ReadInspected) the last paint saw and when it was chosen (local seconds).
    mutable FGuid TargetShown;
    mutable double TargetAt=-10.;
    // HUD motion batch 3: when each unit in sight came into it (local seconds) and its fold (LDWorldLabels::FLabelFold).
    mutable TMap<FGuid,double> UnitSeenAt;
    mutable TMap<FGuid,LDWorldLabels::FLabelFold> UnitFolds;
    // Each unit's bar as the last paint drew it. A unit the authority reports killed in sight (RecentTerminations) leaves
    // its bar behind for LDWorldLabels::DeathDropSeconds, standing where it died; one that only left sight leaves its bar
    // sinking away for LDWorldLabels::LabelLeaveSeconds (LeavingBars).
    struct FShownBar
    {
        FVector AnchorCm=FVector::ZeroVector;
        FVector2f Offset=FVector2f::ZeroVector;
        FVector2f Extent=FVector2f::ZeroVector;
        float Fraction=0.f;
        // The health fill's ink, for a bar leaving sight.
        FLinearColor Fill=FLinearColor::White;
    };
    mutable TMap<FGuid,FShownBar> ShownBars;
    mutable TArray<TPair<FShownBar,double>> DyingBars;
    mutable TArray<TPair<FShownBar,double>> LeavingBars;
    void ForgetUnits() const;
};
