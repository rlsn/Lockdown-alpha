#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "UI/LDUIPaint.h"

struct FLDKillNotice;

// HUD motion batch 3 (PO 2026-12-19, the bold tier of every mock): when the score bar, the emblem's handoff, the camp reward,
// the spray bar, the vote's reveal, the countdowns, the max-level overflow and the respawn start to move, and the curves they
// follow. Every instant is taken from a server-confirmed change of the read model the HUD already shows, in local real
// seconds; nothing here predicts, guesses or feeds anything back.
namespace LDHudBeats
{
    // Clips what is drawn while it lives to Box (the layer's units).
    struct LOCKDOWN_API FClip
    {
        FClip(const LDUIPaint::FContext& P,const FBox2D& Box);
        ~FClip();
        FClip(const FClip&)=delete;
        FClip& operator=(const FClip&)=delete;
    private:
        FSlateWindowElementList& Elements;
    };

    // ---- 01 score bar: the 章数 tags under the seat plates, the seats ordered by them ----
    struct FSeatScore
    {
        int32 Seat=INDEX_NONE;
        int32 Score=0;
    };
    // Most delivered emblems first; equal scores keep seat order.
    LOCKDOWN_API TArray<FSeatScore> RankSeats(TConstArrayView<FSeatScore> Seats);
    // The seat alone at the top with at least one emblem (its tag is gold); INDEX_NONE on a tie or when nobody delivered.
    LOCKDOWN_API int32 LeaderOf(TConstArrayView<FSeatScore> Ranked);
    // The figure rolls up over ScoreRollSeconds landing past its place, the plate settles from ScoreSettleFrom; a seat that
    // passes another lifts SwapLift px over it (the passed one sinks SwapSink px and dims) on a SwapSeconds glide that starts
    // SwapDelay after the score; the old leader's gold is cut away from GoldCutAt, the new one's fills from GoldInAt.
    inline constexpr double ScoreRollSeconds=LDMotionTokens::Burst,ScoreSettleSeconds=.32,SwapDelay=.08,SwapSeconds=.44;
    inline constexpr double GoldCutAt=.30,GoldCutSeconds=LDMotionTokens::Land,GoldInAt=.52,GoldInSeconds=LDMotionTokens::Enter,GoldSheenGap=.14,GoldBracketsSeconds=.58;
    inline constexpr float ScoreSettleFrom=LDMotionTokens::SettleBig,SwapLift=14.f,SwapSink=5.f,SwapDim=.45f;
    // 0..1 of a swap's glide (ease in and out), Age after the score changed.
    LOCKDOWN_API float SwapShare(double Age);
    struct LOCKDOWN_API FScoreRace
    {
        struct FRow
        {
            int32 Score=0;
            int32 Place=0;
            int32 FromPlace=0;
            FString Was;
            double ScoreAt=-1.;
            double MovedAt=-1.;
            bool bRose=false;
        };
        TMap<int32,FRow> Rows;
        int32 Leader=INDEX_NONE,OldLeader=INDEX_NONE;
        double LeaderAt=-1.;
        // Ranked: this sample's seats in shown order (RankSeats). The first sample of a match, and a seat seen for the first
        // time, only prime: nothing rolls or swaps for what was already there.
        void Observe(uint32 Match,TConstArrayView<FSeatScore> Ranked,double Now);
        // The seat's place along the strip as it glides (fractional), and its lift (negative: up) at Now.
        float PlaceOf(int32 Seat,double Now) const;
        float LiftOf(int32 Seat,double Now) const;
        // The plate's opacity: a passed seat dims while the riser goes over it.
        float DimOf(int32 Seat,double Now) const;
        void Reset(){*this=FScoreRace();}
    private:
        uint32 SeenMatch=0;
        bool bPrimed=false;
    };

    // ---- 02 the emblem changes hands ----
    enum class EEmblemChange : uint8 { None, Steal, Pickup, Drop };
    inline constexpr double StealMergeSeconds=.3;
    // Only a change of carrier under the same serial plays (a steal, a pickup, a drop); a delivery or the emblem's life
    // running out ends the serial and plays nothing. bOwnLoss: the carrier before was the own contender and is no longer.
    // The server steals as a drop then a pickup. A drop plays at once (no latency on the endgame's key event); a pickup of the
    // same emblem within StealMergeSeconds of it cuts the drop over into one steal from the dropper (bFromDrop: the drop beat
    // was showing, so its ping and ground pulse stop at once and the falling holder mark becomes the flying one).
    // IsPending: a drop that may still turn into a steal (keep observing every frame meanwhile).
    struct LOCKDOWN_API FEmblemWatch
    {
        EEmblemChange Change=EEmblemChange::None;
        FGuid From,To;
        double At=-1.;
        bool bOwnLoss=false;
        // Serial 0: no emblem out. Returns this sample's change (None when nothing changed hands).
        EEmblemChange Observe(uint32 Match,uint64 Serial,const FGuid& Carrier,const FGuid& Self,double Now);
        bool bFromDrop=false;
        bool IsPending(double Now) const{return Change==EEmblemChange::Drop&&At>=0.&&Now-At<=StealMergeSeconds;}
    private:
        uint32 SeenMatch=0;
        uint64 SeenSerial=0;
        FGuid SeenCarrier;
        bool bSeen=false;
    };
    // The old plate cracks (0..CrackSeconds), splits and falls; the gold holder mark lifts at FlightAt and flies FlightSeconds
    // to the new seat; the spine's new plate drops in from PlateAt. The own loss beats red for OwnLossSeconds.
    inline constexpr double HandoffSeconds=.95,HandoffCrackSeconds=.14,HandoffFlightAt=.12,HandoffFlightSeconds=.42,HandoffPlateAt=.28;
    inline constexpr double OwnLossSeconds=.75;
    inline constexpr float HandoffLift=32.f,HandoffDropPx=22.f,HandoffFallPx=44.f;
    // The spine's old plate: two forked cracks, the face greying, then two halves turning and falling with ten splinters.
    LOCKDOWN_API void PaintPlateBreak(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Plate,const FLinearColor& Ink,double Age);

    // ---- 03 the camp reward flies home ----
    inline constexpr int32 CampMotes=8,CampMotesBig=13,MomentumMotes=5,MoteTrail=7;
    // Each mote leaves MoteStagger after the one before, rises MoteRisePx over MoteRiseSeconds and flies MoteFlySeconds.
    inline constexpr double MoteStagger=LDMotionTokens::StaggerStep,MoteRiseSeconds=LDMotionTokens::Enter,MoteFlySeconds=LDMotionTokens::Glide;
    inline constexpr float MoteRisePx=60.f;
    // A reward of at least BigCampXP is an Elite or Ancient camp's (content: 450 and 810) and flies more motes.
    inline constexpr int64 BigCampXP=400;
    LOCKDOWN_API int32 MotesFor(int64 XP,bool bBig);
    // When mote Index lands, from the reward.
    LOCKDOWN_API double MoteLandAt(int32 Index);
    // Where mote Index is Age after the reward, flying From..To; false before it leaves and after it landed.
    LOCKDOWN_API bool MoteAt(int32 Index,int32 Count,double Age,FVector2D From,FVector2D To,FVector2D& Out);
    // The whole flight and its closing sweep.
    LOCKDOWN_API double CampRewardSeconds(int32 Count);

    // ---- 04 the spray bar ----
    // The own spray freezing under another's 画地 and thawing again, as the server reports it (bShown: the spray row shows).
    struct LOCKDOWN_API FFreezeWatch
    {
        double FrozenAt=-1.,ThawAt=-1.;
        bool bFrozen=false;
        void Observe(bool bShown,bool bInFrozen,double Now);
    private:
        bool bSeen=false;
    };
    inline constexpr double FreezeSeconds=LDMotionTokens::Knock,ThawSeconds=LDMotionTokens::Wave,FloorKnockSeconds=LDMotionTokens::Knock;
    inline constexpr float FloorKnockPx=5.f;
    // The ice's cracks grow in three beats (0, .1, .2 s): .4, .7, 1.
    LOCKDOWN_API float CrackShare(double SinceFrozen);
    // The highest floor at or below Progress (0 when none is passed): the stretch it keeps carries a gold rule.
    LOCKDOWN_API float KeptFloor(TConstArrayView<float> Floors,float Progress);
    // An ice shell over the track: cold glass, white cracks grown to Crack, frost at its front and glints.
    LOCKDOWN_API void PaintIce(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Track,float Crack,double Now,float Alpha);
    // The thaw: shards from four places, a chill ring and a white sweep.
    LOCKDOWN_API void PaintThaw(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Track,double Age);

    // ---- 05 the vote's reveal ----
    // The band holds RevealSeconds after the vote closed while the winner is stamped and the others fall; the result strip
    // comes after it.
    inline constexpr double RevealSeconds=1.1,StampSeconds=LDMotionTokens::Roll,LoserCutSeconds=LDMotionTokens::Flick,LoserDropSeconds=.38,RevealGhostLag=.04;
    inline constexpr float StampFrom=LDMotionTokens::StampScale,LoserDropPx=44.f,LoserTilt=1.2f,LoserFade=.22f;
    // The winner's scale: 1.16 down through 1 (a Back rebound) and back to 1.
    LOCKDOWN_API float StampScale(double Age);
    // The corner brackets lock in from 18 px to 5 px.
    LOCKDOWN_API float BracketGap(double Age);
    // A loser's drop (px), after its cut.
    LOCKDOWN_API float LoserDrop(double Age);

    // ---- 07 countdowns ----
    // The segment clock's last ten seconds flip: the changed figure's top half folds down over FlipSeconds with a shadow and
    // the new one comes up from dark; the last three beat harder.
    struct LOCKDOWN_API FClockFlip
    {
        FString Text,Was;
        double At=-1.;
        void Show(const FString& Next,double Now);
        void Reset(){*this=FClockFlip();}
    };
    inline constexpr double FlipSeconds=LDMotionTokens::Flip,ClockFlashSeconds=LDMotionTokens::Flash;
    inline constexpr int32 FlipFrom=10,BeatFrom=3;
    // Whole seconds of an m:ss clock ("0:07" -> 7); -1 when it is not one.
    LOCKDOWN_API int32 SecondsOf(const FString& Clock);
    // The clock block's knock Age after its figure changed with Left seconds left: Settle 1.10, or 1.2 with a Back rebound
    // for the last three.
    LOCKDOWN_API float ClockKnock(int32 Left,double Age);
    LOCKDOWN_API void PaintFlip(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FClockFlip& Flip,const FSlateFontInfo& Font,
        const FLinearColor& Ink,double Now);
    // The delivery's last second: its bar thickens 3 -> 6 px, notched at each of LDHudNext::DeliverUrgeBeat's beats.
    LOCKDOWN_API float DeliverBarHeight(float Progress,int64 DeliverMs);
    LOCKDOWN_API float DeliverBeatAt(int32 Beat,int64 DeliverMs);
    // The delivery's seconds turn from white to gold over its last second.
    LOCKDOWN_API float DeliverGold(float Progress,int64 DeliverMs);
    // Text drawn at Scale about its own anchor without a new font size (no new glyphs in the atlas).
    LOCKDOWN_API void ScaledText(const LDUIPaint::FContext& P,int32 Layer,const FString& Text,const FSlateFontInfo& Font,FVector2D At,
        const FLinearColor& Ink,FVector2D Align,float Scale);

    // ---- 09 max-level overflow ----
    // A stat point earned at the maximum level (no level-up): the own Level is MaxLevel and PointsEarned rose in a sample that
    // brought no level-up. The first sample of a match only primes.
    struct LOCKDOWN_API FOverflowWatch
    {
        double At=-1.;
        int64 Points=0;
        bool Observe(uint32 Match,int32 Level,int32 MaxLevel,int64 PointsEarned,bool bLevelUp,double Now);
    private:
        uint32 SeenMatch=0;
        int64 SeenPoints=-1;
    };
    // The rings close (0..RingSeconds), the bar fills (OverflowFull), turns orange until OverflowLift, the ◆ flies
    // OverflowFly into the points badge; the tag stands OverflowTagSeconds from OverflowFull.
    inline constexpr double OverflowRingSeconds=.5,OverflowFull=LDMotionTokens::Flick,OverflowLift=.27,OverflowFly=LDMotionTokens::Wave,OverflowTagSeconds=1.3;
    inline constexpr double OverflowSeconds=OverflowLift+OverflowFly+.45;

    // ---- 10 respawn ----
    // The health bar lights cell by cell (CellSeconds each, white then green); the skill slots brighten SlotStagger apart.
    inline constexpr int32 RespawnCells=9;
    inline constexpr double CellSeconds=.05,CellFlashSeconds=LDMotionTokens::Flick,SlotStagger=LDMotionTokens::StaggerSlot,SlotBrightSeconds=LDMotionTokens::Land,RespawnGlowSeconds=.35;
    inline constexpr float PortraitPop=LDMotionTokens::PortraitPop;
    // The share of the bar shown Age after the respawn (up to Health).
    LOCKDOWN_API float RespawnShown(double Age,float Health);
    // How white a cell still is (1 just lit, 0 settled; 0 before it lights).
    LOCKDOWN_API float CellFlash(int32 Cell,double Age);
    // The dark over skill slot Index (1 dark .. 0 bright).
    LOCKDOWN_API float SlotDark(int32 Index,double Age);
    LOCKDOWN_API double RespawnSeconds();

    // ---- 11 dash charges: the segmented lip over a charged slot ----
    // The ready charges and the share the recovering one has come back (0..1), by the server's own charge rule
    // (LDCombatSourceRules::ChargesReady, the formula the cost check and the read model use).
    struct FChargeState
    {
        int32 Ready=0;
        float Refill=0.f;
    };
    LOCKDOWN_API FChargeState ChargeStateOf(int64 ReadyAtMs,int64 NowMs,int32 Charges,int64 ChargeMs);
    enum class EChargeChange : uint8 { None, Spend, Back };
    // The ready count's confirmed changes of one charged slot: a spend only with a later ReadyAtMs from the server (never on
    // the key press), a return when the same track passes a charge on the clock (or the server brings it closer). The first
    // sample of a life, a slot without spare charges and a change of the charge count only prime. SpentPip and BackPip count
    // from the left (the ready ones first); FullAt: the return that filled every charge.
    struct LOCKDOWN_API FChargeWatch
    {
        int32 Charges=0,Ready=0;
        int32 SpentPip=INDEX_NONE,BackPip=INDEX_NONE;
        double SpentAt=-1.,BackAt=-1.,FullAt=-1.;
        EChargeChange Observe(uint32 Match,uint32 Life,int32 InCharges,int64 ReadyAtMs,int64 ChargeMs,int64 NowMs,double Now);
        // Something of the lip or the face still moves at Now.
        bool IsMoving(double Now) const;
        void Reset(){*this=FChargeWatch();}
    private:
        uint32 SeenMatch=0,SeenLife=0;
        int64 SeenReadyAtMs=0;
        bool bSeen=false;
    };
    // The lip stands over a slot with spare charges, except while D's cancel capsule stands in its place (the capsule wins
    // and the lip comes back when it ends).
    LOCKDOWN_API bool ChargeLipShown(int32 Charges,double CapsuleAge,double CapsuleSeconds);
    // Spend: the segment drains in SpendDrainSeconds, SpendShards splinters leave it, the icon dips SpendDipPx and the face
    // takes a white press. Return: white back to cyan over BackWhiteSeconds, a pop past full, two bursts BackBurstGap apart,
    // a face sweep and a frame burst, the pointer arc's piece flashing ArcFlashWidth px for ArcFlashSeconds. All back: a white
    // sweep along the lip FullSheenDelay after the last return.
    inline constexpr double SpendDrainSeconds=LDMotionTokens::Flick,SpendPressSeconds=LDMotionTokens::Flick,SpendDipSeconds=LDMotionTokens::Knock,SpendDipDownSeconds=.04,SpendShardSeconds=LDMotionTokens::Burst,SpendEdgeSeconds=.18;
    inline constexpr double BackWhiteSeconds=LDMotionTokens::Flip,BackPopSeconds=LDMotionTokens::Settle,BackBurstGap=.08,BackFaceSheenAt=.04,BackFaceSheenSeconds=.42,BackFrameAt=.03;
    inline constexpr double FullSheenDelay=.1,FullSheenSeconds=LDMotionTokens::Burst,ArcFlashSeconds=LDMotionTokens::Roll;
    inline constexpr float SpendDipPx=5.f,ArcFlashWidth=4.5f,BackFrameScale=LDMotionTokens::PopScale;
    inline constexpr int32 SpendShards=7;
    // The icon's dip (px, downwards) Age after a spend.
    LOCKDOWN_API float SpendDip(double Age);
    // The returned segment's height scale Age after it came back: from .4 up past full and back to 1.
    LOCKDOWN_API float BackPop(double Age);
    // How bright the recharging segment's front is: .6, rising to 1 over the last 20% of its recovery.
    LOCKDOWN_API float RefillHeat(float Refill);
    // The pointer arc's piece Age after its charge came back: its width and how white it still is (1 at once, 0 settled).
    LOCKDOWN_API float ArcFlashWhite(double Age);
    // The lip: an ink slab across Lip with Charges leaning segments (cyan when ready, a gradient with a glowing front while
    // one recovers) and their spend, return and all-back motion.
    LOCKDOWN_API void PaintChargeLip(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Lip,const FChargeState& State,int32 Charges,
        const FChargeWatch& Watch,double Now,bool bReduced);
    // Count splinters flying from At up to Reach px and falling; nothing after Duration (the lip's and the plates' small breaks).
    LOCKDOWN_API void Splinters(const LDUIPaint::FContext& P,int32 Layer,FVector2D At,const FLinearColor& Ink,double Age,double Duration,
        int32 Count,float Reach,int32 Seed);

    // ---- 12 the own assist moment ----
    // A new public kill notice naming the own contender among its assisters (server-confirmed), and what the own growth it
    // brought was: only the real rises of CumulativeXP and the earned points seen with it (a level's own points left out),
    // never a figure from the content. A rise in the notice's sample or within AssistPayWaitSeconds after it belongs to it; one
    // just before it (AssistLookBackSeconds) is taken too, but its flights already played (bEarly). The first sample of a
    // match only primes.
    struct LOCKDOWN_API FAssistWatch
    {
        struct FPay
        {
            uint64 Serial=0;
            FGuid Victim;
            double At=-1.;
            // When the growth was seen (<0: not yet).
            double PaidAt=-1.;
            int64 XP=0,Points=0;
            bool bEarly=false;
            bool bLevelUp=false;
            // The victim was a public trending contender in this sample or the one before.
            bool bTrending=false;
            // The level bar's share before the pay (the HUD's; <0 unknown).
            float BarFrom=-1.f;
            bool IsPaid() const{return PaidAt>=0.;}
        };
        TArray<FPay> Pays;
        // What this growth sample gave an assist (its plate's motes carry it home instead of the camp motes and the chip's flight).
        int64 SampleXP=0,SamplePoints=0;
        // New own assists in this sample, oldest first (their serials). Trending: the public trending contenders now.
        TArray<uint64> Observe(uint32 Match,const TArray<FLDKillNotice>& Notices,const FGuid& Self,TConstArrayView<FGuid> Trending,double Now);
        // One sample of the own growth: CumulativeXP, the points earned so far and those a level-up in it brought. Returns the
        // assist it paid, if any.
        FPay* ObserveGrowth(uint32 Match,int64 XP,int64 Points,int64 LevelPoints,bool bLevelUp,double Now);
        const FPay* Find(uint64 Serial) const;
        // An assist no plate will show: its growth goes the usual way.
        void Drop(uint64 Serial);
    private:
        uint32 SeenMatch=0,GrowthMatch=0;
        uint64 SeenSerial=0;
        bool bPrimed=false,bGrowthPrimed=false;
        int64 SeenXP=0,SeenPoints=0;
        TArray<FGuid> TrendingWas;
        double LooseAt=-1.;
        int64 LooseXP=0,LoosePoints=0;
        bool bLooseLevelUp=false;
    };
    inline constexpr double AssistPayWaitSeconds=1.,AssistLookBackSeconds=.5;
    inline constexpr int32 AssistMostPays=8,AssistXPMotes=4,AssistPointMotesMost=3,AssistMoteTrail=6;
    // A bounty assist (within the bounty window of a trending victim): the victim was trending and the points it really paid
    // are more than a plain assist's AssistPoints.
    LOCKDOWN_API bool IsBountyAssist(const FAssistWatch::FPay& Pay,int64 AssistPoints);
    // One orange mote per point paid, at most AssistPointMotesMost.
    LOCKDOWN_API int32 AssistPointMotes(int64 Points);
    // The plate (one size under the K.O.'s): AssistSeconds long; it wipes open over AssistOpenSeconds with a white cut on its
    // front, bursts at AssistBurstAt, a plate-wide hairline runs and goes, the 助攻 label sweeps, the victim is struck out from
    // AssistStrikeAt (splinters at AssistShardsAt), the pay line comes in at AssistPayAt and a slanted cut closes it from the
    // left over the last AssistExitSeconds.
    inline constexpr double AssistSeconds=1.3,AssistOpenSeconds=LDMotionTokens::Knock,AssistExitSeconds=.18,AssistBurstAt=LDMotionTokens::Flick,AssistBurstSeconds=LDMotionTokens::Sheen;
    inline constexpr double AssistRuleRun=LDMotionTokens::Flip,AssistRuleGoneAt=LDMotionTokens::Land,AssistRuleGone=LDMotionTokens::Knock,AssistSheenAt=LDMotionTokens::Enter,AssistSheenSeconds=LDMotionTokens::Burst;
    inline constexpr double AssistStrikeAt=LDMotionTokens::Knock,AssistStrikeSeconds=LDMotionTokens::Enter,AssistShardsAt=LDMotionTokens::Burst,AssistShardSeconds=LDMotionTokens::Burst,AssistPayAt=LDMotionTokens::Flick,AssistPayIn=.18;
    // The figures roll from 0 over AssistRollSeconds from AssistRollAt (or from when the pay is known, if later), turn white to
    // gold AssistGoldAfter into the roll and settle from AssistSettleFrom as it ends.
    inline constexpr double AssistRollAt=.14,AssistRollSeconds=LDMotionTokens::Sheen,AssistGoldAfter=LDMotionTokens::Enter,AssistGoldSeconds=LDMotionTokens::Knock,AssistSettleSeconds=LDMotionTokens::Land;
    // The motes: lilac ones leave from AssistXPMoteAt AssistXPMoteGap apart and fly AssistXPMoteFly; orange ones from
    // AssistPointMoteAt; the points badge rebounds from AssistBadgeFrom as each lands.
    inline constexpr double AssistXPMoteAt=.42,AssistXPMoteGap=.07,AssistXPMoteFly=.5,AssistPointMoteAt=.5,AssistPointMoteGap=.09,AssistPointMoteFly=.44;
    inline constexpr float AssistPlateH=46.f,AssistWordW=92.f,AssistSeatW=44.f,AssistSeatH=34.f,AssistPad=18.f;
    inline constexpr float AssistSettleFrom=1.25f,AssistBadgeFrom=1.45f;
    inline constexpr float AssistPlateW=AssistWordW+AssistPad+AssistSeatW+AssistPad;
    // When the figures start rolling, Age 0 being the plate's start and PaidAge when the pay was known on it.
    LOCKDOWN_API double AssistRollStart(double PaidAge);
    // The shown figure: 0 rolling up to Value (at least 1 once it moves when bAtLeastOne).
    LOCKDOWN_API int64 AssistRolled(int64 Value,double Age,double PaidAge,bool bAtLeastOne);
    // When mote Index leaves (plate seconds), the pay known PaidAge into the plate.
    LOCKDOWN_API double AssistXPMoteLeave(int32 Index,double PaidAge);
    LOCKDOWN_API double AssistPointMoteLeave(int32 Index,double PaidAge);
    // The last thing the moment draws (its motes and the bar's closing sweep), plate seconds.
    LOCKDOWN_API double AssistTailSeconds(double PaidAge);
}
