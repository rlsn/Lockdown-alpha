#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Audio/LDAudioTypes.h"
#include "LDWorldFeedback.generated.h"
struct FLDCombatOwnerView;
struct FLDProgressionView;
struct FLDKillFeedView;
struct FLDWorldView;
struct FLDDemoContentDefinitions;
struct FLDDemoContentParameters;
class FLDDemoContentSnapshot;
class ALDPlayerController;
class ALDGameState;

// Feedback where the player is looking (APP_SPEC 8): numbers over the own body and over visible units, the own rewards
// beside the own body, and level-up and own-kill confirmations above it. Local presentation of approved facts only; it
// never predicts, extrapolates or changes a gameplay value.
namespace LDWorldFeedback
{
    // DealtConfirm: the own receipt of a hit the own body landed (LDHitFeel), shown as a short word in front of it when it
    // broke a shield, crit or killed (an ordinary hit has no word).
    // ChainEnd (#305): the end of one of the own body's counted chains (Amount = its steps), a word over the own body.
    // Resisted (ST-01): a hard control or push on a body (own or visible) cut short or refused by diminishing returns, the
    // control budget or steadiness ("抵抗"). ST-02: Immune, a hostile hit on a body (own or visible) nullified by respawn
    // protection ("免疫"). Both show as a tag beside the body's bar (ULDWorldLabels), never as a float; UnitCast likewise
    // reads as its caster's read bar there.
    // ST-02: Absorbed, a new visible hit on a unit that its shield took whole, so no damage number shows ("吸收"; the
    // public shield bar is quantized, so no amount). CB-05: Missed, the own basic that lost sight of its target during the windup ("未命中").
    // CB-02: DashStopped, the own dash clamped to no distance by an enemy right ahead. CB-06: Relocated, a visible body the
    // server moved off stuck ground ("脱困").
    enum class EKind : uint8 { DamageTaken, Heal, ShieldGain, ShieldAbsorbed, UnitDamage, UnitHeal, Experience, LevelUp, Kill, UnitCast, DealtConfirm,
        UnitReaction, ChainEnd, RecoveryPack, Resisted, Immune, Absorbed, Missed, DashStopped, Relocated };
    struct FEvent
    {
        EKind Kind=EKind::DamageTaken;
        int64 Amount=0;            // whole points (half-up from P2) or XP; LevelUp: stat points newly earned; Kill: 1
        bool bOwn=true;            // anchored to the own body, otherwise to the visible unit Handle/Epoch
        FGuid Handle;
        uint32 Epoch=0;
        int32 Level=0;             // LevelUp: the level reached
        int32 CardOffers=0;        // LevelUp: card offers it queued
        FString Name;              // Kill: the victim's public roster name; UnitCast: the cast's display name; LevelUp: the
                                   // components it granted (#198 B), joined; empty when unknown or none
        double SampledAtServerSec=0; // UnitDamage/UnitHeal: SampledAtServerSec of the frame that showed the change
        uint8 HitFlags=0;          // DealtConfirm: the receipt's LDObservation::EHitFlags; UnitDamage: the unit's new hit's
        int64 HitAtMs=0;           // UnitDamage/Absorbed: the authority instant of the unit's new hit in that frame; 0 none
        FGuid HitId;               // UnitDamage/Absorbed: that new hit's observer-scoped id (RecentHitId); none without one
        uint32 PeriodicSource=0;   // DamageTaken: the opaque source key of damage-over-time ticks (0: any other loss)
        int32 Tier=0;              // DamageTaken/UnitDamage: DamageTier of the hit against the body's max HP
        uint8 Element=0;           // UnitReaction: the element that set it off (ELDCombatElement), its ink
    };
    // Spec §12: a damage number grows with its share of the struck body's max HP: 0 below 10%, 1 to 30%, 2 to 60%, 3 from 60%
    // (the top tier shakes).
    LOCKDOWN_API int32 DamageTier(int64 DamageP2,int64 MaxHpP2);
    // Stat points earned so far: the unspent ones, every allocated point and the shop's spending (#198).
    LOCKDOWN_API int64 PointsEarned(const FLDProgressionView& Progression);
    // The sound of a feedback event as it is presented: a heal (own or a visible unit's) and an own shield gained.
    LOCKDOWN_API ELDAudioCue CueOf(EKind Kind);
    // The font scale of a tier (1 for tier 0).
    LOCKDOWN_API float DamageTierScale(int32 Tier);
    // UI-18: the shortest straight step (up, down, left or right, at most Reach) that takes a float's Rect off every Chrome
    // box (the HUD's reserved areas) and keeps it inside Screen; zero when it is already clear or no such step exists.
    LOCKDOWN_API FVector2D OffChrome(const FBox2D& Rect,TConstArrayView<FBox2D> Chrome,double Reach,const FVector2D& Screen);
    // One sample of the SC-07 inputs: the owner's own projections, room-public DTOs and the current authorized frame of
    // this match and life (nullptr otherwise). The tracker re-checks every match, life and generation itself.
    struct FSample
    {
        uint32 Match=0;
        uint32 Life=0;
        ELDLifePhase LifePhase=ELDLifePhase::Unspawned;
        FGuid Self;
        const FLDCombatOwnerView* OwnCombat=nullptr;
        const FLDProgressionView* Progression=nullptr;
        // Content parameters: a level-up counts its card offers with the growth rule (LDProgression::LevelUpOfferSources).
        const FLDDemoContentParameters* Parameters=nullptr;
        const FLDKillFeedView* KillFeed=nullptr;
        uint32 PublicGeneration=0;
        // Authority clock sample, used only for the kill-feed freshness rule.
        bool bClock=false;
        int64 NowMs=0;
        const FLDWorldView* Frame=nullptr;
        // Public roster name of a contender; empty when the roster does not list it.
        TFunction<FString(const FGuid&)> RosterName;
        // Display name of a visible cast's ability native id; empty when unknown.
        TFunction<FString(uint8)> CastName;
    TFunction<FString(uint8)> MonsterCastName;
    };
    // The sample of PC's own projections, the room-public views of Public and PC's current authorized frame of this match
    // and life (none while dead or for another generation), as both the feedback layer and the playtest log observe it.
    // Content resolves cast display names (stable ids without it). Pointers stay valid until the next relay update.
    LOCKDOWN_API void MakeSample(const ALDPlayerController& PC, const ALDGameState& Public,
        const FLDDemoContentDefinitions* Content, FSample& Out);
    // Turns consecutive samples into events. The first sample of a match only primes (and so does the first body view
    // of a life, the first frame of an observation generation and the first valid growth view after a missing one);
    // older or foreign generations never produce events. XP floats for every reward that grants it.
    class LOCKDOWN_API FTracker
    {
    public:
        // Same freshness as the HUD kill feed: an own kill already older when first seen is marked seen silently.
        static constexpr int64 KillNoticeFreshMs=6000;
        // Whether the own body landed a confirmed hit (its owner receipt, LastDealtAtMs) at the authority instant AtMs,
        // within DealtToleranceMs: a visible unit's hit at that instant is the own. The receipt never names its target,
        // so the instant is the link; the newest DealtHistory receipts are kept.
        bool DealtAt(int64 AtMs) const;
        static constexpr int64 DealtToleranceMs=2;
        static constexpr int32 DealtHistory=32;
        // Whether the visible unit's hit (its Handle and observer-scoped RecentHitId) is a damage-over-time tick the own body
        // dealt: one of the owner-only periodic receipts (FLDCombatCueFacts::PeriodicDealtIds) scoped to that handle.
        bool PeriodicDealtOn(const FGuid& Handle,const FGuid& ScopedId) const;
        void Observe(const FSample& Sample,TArray<FEvent>& Out);
        // Observation paused (the layer was hidden): body and unit baselines prime again, so changes made while nobody
        // watched never read as one fresh hit. Rewards, levels and kills keep their baselines.
        void Interrupt();
    private:
        struct FUnit
        {
            FGuid Handle;
            uint32 Epoch=0;
            bool bCamp=false;
            int64 HPP2=0;
            int64 MaxP2=0;
            FGuid RecentHitId;
            double SampledAtSec=0;
            // The unit's cue (ELDObservedActionCue), its age and cast ability in that frame, so a new cast is told apart.
            uint8 Cue=0;
            uint16 CueAgeMs=0;
            // The unit's reaction cue in that frame (spec §12: a new one floats its name).
            uint8 Reaction=0;
            uint16 ReactionAgePlusOneMs=0;
            uint8 ReactionElement=0;
            uint8 Ability=0;
            // The unit's floated body event in that frame (ST-01 resisted, ST-02 immune; else 0): a new one floats its word.
            uint8 BodyEvent=0;
            uint16 BodyEventAgePlusOneMs=0;
        };
        void Reset(uint32 InMatch);
        void ObserveBody(const FSample& Sample,TArray<FEvent>& Out);
        void ObserveGrowth(const FSample& Sample,TArray<FEvent>& Out);
        void ObserveKills(const FSample& Sample,TArray<FEvent>& Out);
        void ObserveUnits(const FSample& Sample,TArray<FEvent>& Out);
        uint32 Match=0;
        bool bBody=false;
        uint32 BodyLife=0;
        uint64 BodyRevision=0;
        int64 BodyAsOfMs=0;
        int64 HPP2=0;
        int64 MaxHPP2=0;
        int64 ShieldP2=0;
        int64 ShieldEndsAtMs=0;    // end of the shield status listed with the baseline; 0 when none was listed
        int64 DealtAtMs=0;         // the own hit receipt of the baseline (LastDealtAtMs)
        int64 ReactionAtMs=0;      // the own body's last reaction of the baseline (Cues.LastReactionAtMs)
        int64 ResistedAtMs=0;      // the own body's last body event of the baseline (Cues.LastEventCueAtMs, ST-01/ST-02)
        int64 MissAtMs=0;          // the own body's last missed basic of the baseline (Cues.LastMissAtMs, CB-05)
        int64 DashStoppedAtMs=0;   // the own body's last dash clamped to nothing of the baseline (Cues.LastDashStoppedAtMs, CB-02)
        int64 RecoveryPackAtMs=0;
        TArray<int64> DealtInstants;  // the own receipts seen this match, newest last (DealtAt)
        TArray<FGuid> PeriodicDealt;  // the own periodic receipts seen this match, newest last (PeriodicDealtOn)
        uint32 PeriodicDealtSerial=0; // the dealt ring's serial already read
        uint32 PeriodicTakenSerial=0; // the taken ring's serial already read
        bool bChains=false;        // the chain ends of this match are primed
        uint64 ChainSerial=0;      // the newest own chain end already told
        bool bGrowth=false;
        uint8 Level=0;
        // Earned stat points: the unspent plus the allocated ones, so an allocation in the same sample never hides a grant.
        int64 PointsEarned=0;
        int64 XP=0;
        bool bKills=false;
        uint64 KillSerial=0;
        bool bFrame=false;
        uint32 FrameGeneration=0;
        uint32 FrameRevision=0;
        TArray<FUnit> Units;
    };
    // "-37", "+12", then the LDTerms lines: shield gained/absorbed, experience, level-up and kill (an unlisted victim reads
    // LDTerms::UnknownVictim),
    LOCKDOWN_API FString Text(const FEvent& Event);
    LOCKDOWN_API FString ReactionText(const FEvent& Event,bool bFirstMatch,uint16& SeenReactions);
    // A reaction's merged line on one target: its name, then " ×N" from the second on ("发酵", "发酵 ×3").
    LOCKDOWN_API FString ReactionCountText(const FString& Name,int32 Count);
    // Damage numbers float only for the own body's damage: what it took (red) and what it dealt (warm white; a critical
    // hit gold). A visible unit's drop is the own when its new hit's instant is an own hit receipt (FTracker::DealtAt), or
    // its hit is an own damage-over-time tick (FTracker::PeriodicDealtOn); such ticks roll into one growing number per
    // target while each lands within RollingMergeSeconds of the last, and so do the ticks the own body takes, per source.
    // Other units hurting each other float nothing: their bars' trails show it.
    inline constexpr double RollingMergeSeconds=.6;
    // A visible unit's number waits for the relay's presentation clock to reach the frame that produced it, so it shows
    // with the proxy's delayed hit pose. It is released once the clock reaches its stamp, at once without a clock and
    // after UnitHoldMaxSeconds of local time at most; it is dropped as soon as its unit is no longer presented.
    // The own body is not delayed: its numbers and the rewards never wait.
    enum class EUnitHold : uint8 { Hold, Release, Drop };
    // Longer than the relay's longest presentation delay (LDObservedPresentation::MaxDelaySeconds, checked in
    // LDWorldFeedback.cpp), so a number only falls back to local time when the clock really stalls.
    inline constexpr double UnitHoldMaxSeconds=.7;
    LOCKDOWN_API EUnitHold UnitHold(bool bPresented,bool bPresentationClock,double PresentationAtServerSec,double SampledAtServerSec,double HeldSeconds);

    // A number's scale Age seconds after it was born and LifeProgress (0..1) through its life: it lands from BirthScale, then
    // shrinks to LeaveScale as it fades.
    constexpr float BirthScale=1.75f,LeaveScale=.9f;
    constexpr double SettleSeconds=.14;
    LOCKDOWN_API float NumberScale(double Age,float LifeProgress);
    // The spark of an own confirmed hit on the unit it struck: a ring and a few short rays.
    constexpr double SparkRingSeconds=.22,SparkRaySeconds=.19;
    constexpr float SparkRingGrowth=2.6f;
    constexpr int32 SparkRays=5;
    struct FSpark
    {
        FGuid Handle;
        uint32 Epoch=0;
        double BornAt=0;
    };

    // Shown records of the widget, stamped with local presentation time.
    struct FHeldNumber
    {
        FEvent Event;
        double QueuedAt=0;
    };
    struct FFloater
    {
        FEvent Event;
        FString Text;
        double BornAt=0;
        double PopAt=0;            // a merged number pops again without restarting its rise
        // Own numbers: 0 centred over the own bars, then alternating right and left. Unit numbers: step*2+side (0 right,
        // 1 left) beside the body. Rewards: row beside the own body.
        int32 Lane=0;
        // UI-18: the step off the HUD chrome once one was needed; kept for the float's life so it never jumps sides.
        mutable FVector2D ChromeStep=FVector2D::ZeroVector;
        // A rolling damage-over-time number: when it last grew (RollingMergeSeconds counts from there).
        bool bRolling=false;
        double LastAddAt=0;
        // A reaction's count on its target (ReactionCountText).
        int32 Count=1;
    };
}

// Full-viewport layer above the world labels that is never hit-tested or focused; ULDUIRoot shows it exactly while the
// in-match HUD is. Ticks observe the owner's approved facts of the running match; paints draw only for the living owner.
// A unit's numbers show with its delayed presented pose and last only while that unit is presented (no LastSeen).
UCLASS()
class LOCKDOWN_API ULDWorldFeedback : public UUserWidget
{
    GENERATED_BODY()
public:
#if WITH_DEV_AUTOMATION_TESTS
    // DEV scenarios: every own reward line ("+60 <LDTerms::Experience>") this widget presented in the current match, in order.
    const TArray<FString>& DevPresentedRewards() const { return DevRewards; }
#endif
    // The world labels layer painted under this one; a float steps off its drawn site plates as off the HUD chrome.
    void SetLabelLayer(const class ULDWorldLabels* UnderLayer);
protected:
    virtual void NativeTick(const FGeometry& Geometry,float Delta) override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override;
private:
    void Present(const LDWorldFeedback::FEvent& Event,double Now);
    void ClearShown();
    LDWorldFeedback::FTracker Tracker;
    // Visible-unit numbers waiting for the presentation clock (UnitHold), in arrival order.
    TArray<LDWorldFeedback::FHeldNumber> Held;
    TArray<LDWorldFeedback::FFloater> Floaters;
    TArray<LDWorldFeedback::FSpark> Sparks;
    TWeakObjectPtr<const class ULDWorldLabels> LabelLayer;
    // The level-up rings and streaks round the own feet; its words are the HUD's (ULDHUD personal lane), never a banner here.
    double LevelUpAt=-1;
    double LastTickAt=-1;
    // The own screen edge flash (ULDImpactFxSubsystem::ScreenFlashAlpha), drawn under every line.
    mutable FSlateBrush EdgeBrush;
    uint32 ShownMatch=0;
    uint32 ShownLife=0;
    uint16 GuidedReactions=0;
    // Approved public definitions, only for the display names of visible casts; loaded once per widget.
    TSharedPtr<const FLDDemoContentSnapshot> DisplayContent;
    bool bDisplayContentTried=false;
#if WITH_DEV_AUTOMATION_TESTS
    TArray<FString> DevRewards;
    uint32 DevRewardsMatch=0;
#endif
};
