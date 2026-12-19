#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"

// Shared in-match presentation tokens, so the HUD band, overhead bars, world feedback and minimap keep one visual
// language: the own body reads green, other contenders red, camp members dark red, momentum orange and the shield cyan
// (the colour roles below).
// Local presentation only; no gameplay value or rule lives here. Sizes are Slate units at the 1080p reference.
namespace LDHUDStyle
{
    // Surfaces and text
    inline const FLinearColor PanelFill(.025f,.045f,.07f,.94f);
    inline const FLinearColor PanelRim(.42f,.55f,.62f,.45f);
    inline const FLinearColor TextPrimary(.94f,.96f,.98f);
    inline const FLinearColor TextSecondary(.70f,.78f,.84f);
    inline const FLinearColor TextAccent(1.f,.82f,.40f);
    inline const FLinearColor TextWarning(1.f,.70f,.45f);
    // Own status squares: what helps the bearer is edged green, what hurts it red (LDHUD::FSelfIconView::bPositive).
    inline const FLinearColor StatusPositive(.45f,.95f,.50f);
    inline const FLinearColor StatusNegative(1.f,.47f,.42f);
    // Outline behind world-anchored text and bars, so they read over any ground or body.
    inline const FLinearColor Rim(0.f,0.f,0.f,.85f);

    // Colour roles of every health, shield and momentum fill (combat HUD review 2026-12-12), the same on the overhead bars,
    // the action bar, the target card and the minimap: the own body green (live red when low), enemy contenders red, camp
    // members dark red, the shield cyan, momentum orange. Colour blind (#331, Okabe-Ito): own sky blue (gold when low),
    // enemies orange. sRGB hex, converted to linear.
    inline const FLinearColor OwnHealth=FLinearColor(FColor(0x4A,0xDE,0x80));
    inline const FLinearColor OwnHealthColorblind=FLinearColor(FColor(0x38,0xBD,0xF8));
    // The same inks as LDBroadcast::LiveRed and LDBroadcast::Gold.
    inline const FLinearColor OwnHealthLow=FLinearColor(FColor(0xE8,0x00,0x2E));
    inline const FLinearColor OwnHealthLowColorblind=FLinearColor(FColor(0xFF,0xD2,0x3D));
    inline FLinearColor OwnHealthFill(bool bLow,bool bColorblind)
    {
        return bLow?(bColorblind?OwnHealthLowColorblind:OwnHealthLow):(bColorblind?OwnHealthColorblind:OwnHealth);
    }
    inline const FLinearColor EnemyHealth=FLinearColor(FColor(0xE0,0x31,0x31));
    inline const FLinearColor EnemyHealthColorblind=FLinearColor(FColor(0xF9,0x73,0x16));
    // A contender who cannot be attacked right now (anyone in a rest): never the hostile red.
    inline const FLinearColor PeacefulHealth(.16f,.42f,.78f);
    inline const FLinearColor CampHealth=FLinearColor(FColor(0xB8,0x3B,0x3B));
    // A camp's growth stage in one of four bands: base, stages 1-3, 4-6 and 7 and up (an unknown stage reads as base). A
    // commission camp's glyph square takes the band's colour, grey to pale red to coral to the live red, and the top band
    // glows red. Camp members and minimap camps show the own verdict instead (LDCampThreat). Clear of the actionable orange,
    // gold and the commission teal.
    constexpr int32 CampBands=4;
    inline int32 CampBand(int32 Stage)
    {
        return Stage<=0?0:Stage<=3?1:Stage<=6?2:3;
    }
    inline FLinearColor CampBandInk(int32 Band)
    {
        switch(Band)
        {
        case 1: return FLinearColor(FColor(0xFF,0xB3,0xA6));
        case 2: return FLinearColor(FColor(0xFF,0x5A,0x47));
        case 3: return FLinearColor(FColor(0xE8,0x00,0x2E));
        default: return FLinearColor(FColor(0xD7,0xDC,0xE2));
        }
    }
    // The bar frame's width in Slate units at 1080p.
    inline float CampBandFrame(int32 Band)
    {
        return 1.5f+.5f*float(FMath::Clamp(Band,0,CampBands-1));
    }
    // The top band's red glow; transparent below it.
    inline FLinearColor CampBandGlow(int32 Band)
    {
        return Band>=CampBands-1?FLinearColor(FColor(0xE8,0x00,0x2E)).CopyWithNewOpacity(.55f):FLinearColor::Transparent;
    }
    // Momentum: one orange wherever it is drawn (overhead, action bar, target card).
    inline const FLinearColor Momentum=FLinearColor(FColor(0xF5,0x9E,0x0B));
    inline const FLinearColor Shield=FLinearColor(FColor(0x00,0xC7,0xFF));
    inline const FLinearColor BarTrack(.04f,.05f,.07f,.85f);
    // A cast's read bar under its caster's overhead bars (the cast's name under it).
    inline const FLinearColor CastRead=FLinearColor(FColor(0xE9,0xD5,0xFF));
    // A minimap camp diamond is its verdict ink this much darker, so the own marker and contenders stand above the camps.
    constexpr float MinimapCampShade=.72f;
    // P3-C ground grammar ④: the carrier sonar's rings (the pulse countdown, the carrier's own clock and the fading echoes) are
    // one cold blue-white single line that passes and fades, never a fill and never the objective gold.
    inline const FLinearColor SonarBlue=FLinearColor(FColor(0x93,0xC5,0xFD));
    constexpr float SonarLineWidth=1.5f;

    // Health bar tick marks, LoL-style (the overhead bars and the action bar): a thin tick every Step HP, a heavy one every
    // Heavy HP. Step starts at 100 and moves up through 250, 500, 1000 and 2500 while two ticks would sit closer than
    // MinGapPx; Heavy is 1000, or 5000 once Step reaches 1000. SpanHP is what the bar's width stands for (its maximum, or
    // health plus shield when they exceed it).
    struct FHealthTicks
    {
        int32 Step=100;
        int32 Heavy=1000;
    };
    inline FHealthTicks HealthTicks(double SpanHP,float BarWidthPx,float MinGapPx=6.f)
    {
        static constexpr int32 Steps[]={100,250,500,1000,2500};
        FHealthTicks Ticks;
        for(const int32 Candidate:Steps)
        {
            Ticks.Step=Candidate;
            if(SpanHP<=0.||double(Candidate)/SpanHP*double(BarWidthPx)>=double(MinGapPx)){break;}
        }
        Ticks.Heavy=Ticks.Step>=1000?5000:1000;
        return Ticks;
    }

    // Floating feedback
    inline const FLinearColor DamageDealt(1.f,.93f,.80f);
    inline const FLinearColor DamageTaken(1.f,.36f,.30f);
    // A critical hit's number and word (LDBroadcast::Gold).
    inline const FLinearColor DamageCritical=FLinearColor(FColor(0xFF,0xD2,0x3D));
    // P1-E: the death recap's 【致命】 diamond beside the last hit's ledger bar.
    inline const FLinearColor RecapFatal=FLinearColor(FColor(0xFF,0x2A,0x3A));
    // P1-E: the high-contrast amber of a 折算 badge (LDHUD::FoldBadge) in a formula line and the skill popup's corner chip.
    inline const FLinearColor FoldAmber=FLinearColor(FColor(0xFF,0xB3,0x1A));
    inline const FLinearColor Heal(.45f,.95f,.50f);
    inline const FLinearColor ShieldGain(.45f,.90f,1.f);
    inline const FLinearColor ExperienceGain(.80f,.66f,1.f);
    inline const FLinearColor Celebration(1.f,.86f,.36f);

    inline const FLinearColor SlotReadyFlash(1.f,.92f,.55f);
    // P3-A 一区一职 (84 px slot): a slot short of momentum draws its picture, glyph square and corner badges at this share
    // of their brightness (the momentum cost corner stays full, its figure grey); the cost corner's grey.
    constexpr float SlotShortDim=.42f;
    inline const FLinearColor SlotCostShort=FLinearColor(FColor(0x94,0xA3,0xB8));
    // The stroke through a sealed respawn's row.
    inline const FLinearColor SpawnSealed=FLinearColor(FColor(0x6B,0x70,0x79));

    // P3-A 顶栏 (1080p units): the final's single-line broadcast spine, the compact target card under it and the gap
    // between; together never taller than TopStackMaxH (LDHUD::TopStack).
    constexpr float TopSpineH=36.f;
    constexpr float TopCardH=46.f;
    constexpr float TopRowGap=6.f;
    constexpr float TopStackMaxH=88.f;
    inline const FLinearColor TopSpineRule=FLinearColor(FColor(0xB4,0x53,0x09));
    // The hover detail popup's width (1080p units, times TextScale) and the Alt formula dock's inset inside it: the dock's lines
    // break at DetailPopupW x scale - FormulaDockInset (LDHUD::WrapFormulaLine), so no formula line runs past its right edge.
    constexpr float DetailPopupW=300.f;
    constexpr float FormulaDockInset=52.f;

    // Build interface palette (sRGB hex, converted to linear): the raised surface, the text, the action, legal, replace and
    // reject marks, and one colour per component type. Combat colours above stay separate.
    inline const FLinearColor UIRaised=FLinearColor(FColor(0x1F,0x27,0x38));
    inline const FLinearColor UIText=FLinearColor(FColor(0xF4,0xEC,0xDE));
    inline const FLinearColor UIAction=FLinearColor(FColor(0xFF,0xE1,0x4A));
    inline const FLinearColor UILegal=FLinearColor(FColor(0x57,0xE3,0x89));
    inline const FLinearColor UIReplace=FLinearColor(FColor(0xFF,0x9A,0x3D));
    inline const FLinearColor UIReject=FLinearColor(FColor(0xFF,0x6A,0x5D));
    // Card types (ELDCardType): each its own colour beside its own shape (LDUIShapes::KindShape); Element stones use #10B981 emerald (#328 §2).
    inline const FLinearColor CardTrigger=FLinearColor(FColor(0xDF,0xE4,0xEE));
    inline const FLinearColor CardModify=FLinearColor(FColor(0x3F,0xD8,0xF0));
    inline const FLinearColor CardConvert=FLinearColor(FColor(0xB5,0x8C,0xFF));
    inline const FLinearColor CardGrow=FLinearColor(FColor(0x7E,0xE0,0x81));
    inline const FLinearColor CardElement=FLinearColor(FColor(0x10,0xB9,0x81));
    // Card hover formulas (LDHUD::FormulaRuns): each attribute and its ratio term in its own colour, one hue apart, all light
    // enough for the dark glass: attack orange, power violet, health green, resist yellow, attack speed pink, move speed teal,
    // haste sky blue, crit red.
    inline const FLinearColor StatAttackDamage=FLinearColor(FColor(0xFF,0x9F,0x43));
    inline const FLinearColor StatAbilityPower=FLinearColor(FColor(0xC0,0x84,0xFC));
    inline const FLinearColor StatHealth=FLinearColor(FColor(0x4A,0xDE,0x80));
    inline const FLinearColor StatResist=FLinearColor(FColor(0xFA,0xCC,0x15));
    inline const FLinearColor StatAttackSpeed=FLinearColor(FColor(0xF4,0x72,0xB6));
    inline const FLinearColor StatMoveSpeed=FLinearColor(FColor(0x5E,0xEA,0xD4));
    inline const FLinearColor StatHaste=FLinearColor(FColor(0x38,0xBD,0xF8));
    inline const FLinearColor StatCrit=FLinearColor(FColor(0xFF,0x6B,0x6B));

    // Type scale calibrated for FontDPI=96 (1 pt = 4/3 px at 1080p; the UI scales by 2/3 at 720p): the smallest step is 14pt
    // (18.7px at 1080p, 12.4px at 720p), so no text drops under 12 px at 720p; key labels and numbers 14-15pt.
    // Every size the interface draws comes from here; TextScale multiplies it.
    constexpr int32 TypeMicro=14;
    constexpr int32 TypeTiny=14;
    constexpr int32 TypeCaption=14;
    constexpr int32 TypeSmall=14;
    constexpr int32 TypeBody=14;
    constexpr int32 TypeText=15;
    constexpr int32 TypeLabel=14;
    constexpr int32 TypeLead=15;
    constexpr int32 TypeHeading=16;
    constexpr int32 TypeTitle=17;
    constexpr int32 TypePage=23;
    constexpr int32 TypeBanner=25;
    constexpr int32 TypeDisplay=26;
    // Title role: the heavy face leans right by 8 degrees.
    constexpr float TitleSkew=.1405f;

    // Local presentation timings (real seconds; never compared with an authority deadline).
    constexpr double FloatSeconds=1.1;
    constexpr double BannerSeconds=2.4;
    constexpr double ReadyFlashSeconds=.45;
    constexpr double NoticeSeconds=2.;
    // An event-feed line fades out over its last half second.
    constexpr double FeedFadeSeconds=.5;

    // Interface motion. Motion is presentation only: it never delays input or a submission, and the reduced combat-effects
    // setting does not change it.
    constexpr double MotionHover=LDMotionTokens::Hover;
    constexpr double MotionSnap=LDMotionTokens::Snap;
    constexpr double MotionInstallLand=.16;
    // A page, panel or card entering and leaving (LDMotion), and a short knock that answers an event.
    constexpr double MotionEnter=LDMotionTokens::Enter;
    constexpr double MotionLeave=LDMotionTokens::Leave;
    constexpr double MotionPulse=LDMotionTokens::Land;
    constexpr float HoverScale=1.04f;
    constexpr float PressScale=.97f;
    constexpr float ReadyPopScale=1.08f;
}
