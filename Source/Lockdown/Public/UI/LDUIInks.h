#pragma once
#include "CoreMinimal.h"

// Every colour the pages and painters use that is not one of the broadcast or HUD tokens (LDBroadcastStyle.h,
// LDHUDStyle.h), grouped by what it says. A .cpp names its colours; it never writes the numbers.
namespace LDInk
{
    // White light and black shade of the given strength over whatever lies below.
    inline FLinearColor Light(float Alpha){return FLinearColor(1.f,1.f,1.f,Alpha);}
    inline FLinearColor Shade(float Alpha){return FLinearColor(0.f,0.f,0.f,Alpha);}

    // Glass plates and their words (workshop, combat HUD).
    inline const FLinearColor GlassDeep=FLinearColor(FColor(0x07,0x0B,0x10));
    inline const FLinearColor GlassLift=FLinearColor(FColor(0x26,0x31,0x3C));
    inline const FLinearColor GlassIce=FLinearColor(FColor(0xF4,0xF7,0xFA));
    inline const FLinearColor GlassMist=FLinearColor(FColor(0xB4,0xBF,0xC9));
    inline const FLinearColor GlassDim=FLinearColor(FColor(0x7C,0x89,0x95));
    inline const FLinearColor GlassEmber=FLinearColor(FColor(0xFF,0x7A,0x2E));
    inline const FLinearColor GlassFlare=FLinearColor(FColor(0xFF,0xB0,0x6A));
    inline const FLinearColor GlassShade=FLinearColor(FColor(0x02,0x04,0x07));

    // Dark grounds: chips, wells, cooldown wedges.
    inline const FLinearColor ChipGround=FLinearColor(FColor(0x12,0x14,0x1A));
    inline const FLinearColor CooldownShade=FLinearColor(FColor(0x06,0x08,0x0B));
    inline const FLinearColor BadgeGround=FLinearColor(FColor(0x16,0x18,0x1E));
    inline const FLinearColor TileHot=FLinearColor(FColor(0x1A,0x1D,0x26));
    inline const FLinearColor OuterRim=FLinearColor(FColor(0x0A,0x0C,0x10));
    inline const FLinearColor TickInk=FLinearColor(FColor(0x08,0x0A,0x0D));
    inline const FLinearColor BarWell=FLinearColor(FColor(0x2A,0x2D,0x34));
    inline const FLinearColor MarkWell=FLinearColor(FColor(0x2B,0x2F,0x37));
    inline const FLinearColor DashRule=FLinearColor(FColor(0x3A,0x3E,0x47));
    inline const FLinearColor WorldChip=FLinearColor(.02f,.03f,.05f,.92f);
    inline const FLinearColor WorldChipCool=FLinearColor(.02f,.035f,.055f,.92f);
    inline const FLinearColor StackGround=FLinearColor(.024f,.031f,.043f,.78f);
    inline const FLinearColor KeyInk=FLinearColor(.01f,.015f,.02f,1.f);

    // Secondary words.
    inline const FLinearColor NoteGrey=FLinearColor(FColor(0x7F,0x86,0x96));
    inline const FLinearColor RuleGrey=FLinearColor(FColor(0xD7,0xDB,0xE0));
    inline const FLinearColor TabGrey=FLinearColor(FColor(0xC2,0xC7,0xD3));
    inline const FLinearColor PlainWords=FLinearColor(.86f,.91f,.96f);
    inline const FLinearColor LeadLine=FLinearColor(.86f,.89f,.93f,.85f);
    inline const FLinearColor CCBarWhite=FLinearColor(FColor(0xF8,0xFA,0xFC));

    // A completed recipe on the build page: its gold, and the pale heart of the lightning between its cards.
    inline const FLinearColor RecipeGold=FLinearColor(FColor(0xF2,0xC1,0x4E));
    inline const FLinearColor RecipePale=FLinearColor(FColor(0xFF,0xE7,0xA3));
    // Gold buttons and calls to act.
    inline const FLinearColor PromptGold=FLinearColor(FColor(0xFF,0xC8,0x3D));
    inline const FLinearColor PromptGoldHot=FLinearColor(FColor(0xFF,0xD8,0x66));
    inline const FLinearColor PromptGoldDown=FLinearColor(FColor(0xE6,0xAE,0x2A));
    inline const FLinearColor PromptGoldWords=FLinearColor(FColor(0x1A,0x13,0x00));
    inline const FLinearColor DangerHot=FLinearColor(FColor(0xF0,0x4A,0x55));
    inline const FLinearColor VoteChip=FLinearColor(FColor(0xFF,0x78,0x45));
    inline const FLinearColor PillCream=FLinearColor(FColor(0xFE,0xF3,0xC7));
    inline const FLinearColor PillBrown=FLinearColor(FColor(0x78,0x35,0x0F));

    // Attributes.
    inline const FLinearColor Brains=FLinearColor(FColor(0xB0,0x7C,0xFF));
    inline const FLinearColor Strength=FLinearColor(FColor(0xF2,0x5F,0x4C));
    inline const FLinearColor ThickSkin=FLinearColor(FColor(0x94,0xA3,0xB8));
    inline const FLinearColor Agility=FLinearColor(FColor(0x2D,0xD4,0xBF));

    // Card words by what they do.
    inline const FLinearColor CardDamage=FLinearColor(FColor(0xFF,0x5C,0x7A));
    inline const FLinearColor CardControl=FLinearColor(FColor(0xB4,0x8C,0xFF));
    inline const FLinearColor CardGuard=FLinearColor(FColor(0x6B,0xE3,0x8A));
    inline const FLinearColor CardMove=FLinearColor(FColor(0x48,0xE0,0xE0));
    inline const FLinearColor CardStat=FLinearColor(FColor(0xFF,0xB8,0x70));
    inline const FLinearColor ScaleTag=FLinearColor(FColor(0x5F,0xE0,0xB0));
    inline const FLinearColor CostTag=FLinearColor(FColor(0xFF,0x86,0x86));

    // Where a figure comes from (stat sheet, damage make-up).
    inline const FLinearColor SourceBase=FLinearColor(FColor(0x6B,0x71,0x7B));
    inline const FLinearColor SourceLevel=FLinearColor(FColor(0xD9,0xDD,0xE3));
    inline const FLinearColor SourceCards=FLinearColor(FColor(0x4A,0x8C,0xFF));
    inline const FLinearColor SourceNow=FLinearColor(FColor(0x45,0xE0,0xF2));
    inline const FLinearColor SourceNowStripe=FLinearColor(FColor(0x1D,0x6A,0x73));
    inline const FLinearColor MakeupSkill=FLinearColor(FColor(0xCB,0xD2,0xD9));
    inline const FLinearColor MakeupCard=FLinearColor(FColor(0x4A,0x9B,0xF0));
    inline const FLinearColor MakeupViolet=FLinearColor(FColor(0xA7,0x8B,0xFA));
    inline const FLinearColor MakeupSky=FLinearColor(FColor(0x7D,0xD3,0xFC));

    // Skill tones and status marks.
    inline const FLinearColor ToneOrange=FLinearColor(FColor(0xFF,0x9F,0x43));
    inline const FLinearColor ToneBlue=FLinearColor(FColor(0x38,0xBD,0xF8));
    inline const FLinearColor ToneGreen=FLinearColor(FColor(0x4A,0xDE,0x80));
    inline const FLinearColor MarkElectrified=FLinearColor(FColor(0xC0,0x84,0xFC));
    inline const FLinearColor MarkBurn=FLinearColor(FColor(0xFB,0x92,0x3C));
    inline const FLinearColor MarkChilled=FLinearColor(FColor(0x67,0xE8,0xF9));
    inline const FLinearColor MarkRotten=FLinearColor(FColor(0x84,0xCC,0x16));
    inline const FLinearColor HelpsColorblind=FLinearColor(.25f,.68f,1.f);
    inline const FLinearColor HurtsColorblind=FLinearColor(1.f,.52f,.10f);
    inline const FLinearColor IconControlled=FLinearColor(.7f,.7f,.7f);
    inline const FLinearColor IconBlocked=FLinearColor(.55f,.55f,.55f);

    // Combat HUD pieces.
    inline const FLinearColor ShortEdge=FLinearColor(FColor(0x7A,0x3D,0x12));
    inline const FLinearColor ShortKey=FLinearColor(FColor(0xFF,0xD0,0xA8));
    inline const FLinearColor QuickWit=FLinearColor(FColor(0x4C,0xF2,0xFF));
    inline const FLinearColor LevelLight=FLinearColor(FColor(0xCC,0xA8,0xFF));
    inline const FLinearColor RecapHigh=FLinearColor(FColor(0x52,0xF0,0x7A));
    inline const FLinearColor RecapLow=FLinearColor(FColor(0xFF,0x3B,0x3B));

    // Cursor.
    inline const FLinearColor CursorSword=FLinearColor(FColor(0xFF,0x47,0x57));
    inline const FLinearColor CursorEdge=FLinearColor(FColor(0xFF,0xD1,0x66));
    inline const FLinearColor CursorBlocked=FLinearColor(FColor(0x94,0x4B,0x52));
    inline const FLinearColor AimGold=FLinearColor(FColor(0xFA,0xCC,0x15));

    // Aim previews on the ground.
    inline const FLinearColor AimPlain=FLinearColor(.36f,.84f,.98f,1.f);
    inline const FLinearColor AimPlainSoft=FLinearColor(.36f,.84f,.98f,.85f);
    inline const FLinearColor AimFire=FLinearColor(1.f,.45f,.16f,.85f);
    inline const FLinearColor AimWater=FLinearColor(.24f,.68f,1.f,.85f);
    inline const FLinearColor AimShock=FLinearColor(1.f,.88f,.24f,.88f);
    inline const FLinearColor AimRot=FLinearColor(122.f/255.f,217.f/255.f,58.f/255.f,.82f);
    // Chill is a pale ice white-cyan: apart from the plain aim cyan (no element) and the deep water blue.
    inline const FLinearColor AimChill=FLinearColor(.78f,.96f,1.f,.85f);
    inline const FLinearColor AimDefault=FLinearColor(1.f,.85f,.45f,.9f);
    inline const FLinearColor AimInRange=FLinearColor(.35f,1.f,.45f,.95f);
    inline const FLinearColor AimOutOfRange=FLinearColor(1.f,.35f,.3f,.95f);

    // World labels and ground marks.
    inline const FLinearColor BossFrame=FLinearColor(FColor(0xD9,0x77,0x06));
    inline const FLinearColor BodyTag=FLinearColor(FColor(0xBF,0xE3,0xFF));
    inline const FLinearColor HammerTag=FLinearColor(FColor(0xF2,0xA6,0x3B));
    inline const FLinearColor HealFlash=FLinearColor(FColor(0x86,0xEF,0xAC));
    inline const FLinearColor EnemySilhouette=FLinearColor(FColor(0xF8,0x71,0x71));
    inline const FLinearColor HoverRed=FLinearColor(FColor(0xFF,0x4D,0x4F));
    inline const FLinearColor IncomingLock=FLinearColor(1.f,.2f,.12f);
    inline const FLinearColor TrapWords=FLinearColor(1.f,.72f,.28f);
    inline const FLinearColor GroundOwn=FLinearColor(1.f,.79f,.47f);
    inline const FLinearColor GroundEnemy=FLinearColor(1.f,.39f,.26f);
    inline const FLinearColor GroundArc=FLinearColor(1.f,.38f,.04f);
    inline const FLinearColor GroundFlash=FLinearColor(1.f,.84f,.62f,.98f);
    inline const FLinearColor RosterWash=FLinearColor(.68f,.76f,.88f);

    // Floating words.
    inline const FLinearColor FloatRecovery=FLinearColor(.25f,1.f,.45f);
    inline const FLinearColor FloatCast=FLinearColor(.85f,.55f,1.f);
    inline const FLinearColor FloatReaction=FLinearColor(1.f,.85f,.35f);
    inline const FLinearColor FloatChainEnd=FLinearColor(1.f,.6f,.2f);
    inline const FLinearColor FloatResist=FLinearColor(.75f,.9f,1.f);
    inline const FLinearColor FloatPlain=FLinearColor(.8f,.8f,.8f);
    inline const FLinearColor FloatFire=FLinearColor(1.f,.45f,.12f);
    inline const FLinearColor FloatWater=FLinearColor(.3f,.65f,1.f);
    inline const FLinearColor FloatShock=FLinearColor(.75f,.45f,1.f);
    inline const FLinearColor FloatChill=FLinearColor(.45f,.95f,1.f);
    inline const FLinearColor FloatRot=FLinearColor(.55f,.9f,.25f);
    inline const FLinearColor FloatPhysical=FLinearColor(.85f,.9f,.95f);
    inline const FLinearColor FloatDamage=FLinearColor(1.f,.93f,.72f);

    // Minimap.
    inline const FLinearColor MapTeal=FLinearColor(.20f,.90f,.82f);
    inline const FLinearColor MapViolet=FLinearColor(.74f,.48f,1.f);
    inline const FLinearColor MapLowBlocker=FLinearColor(FColor(0x31,0x48,0x52));
    inline const FLinearColor MapBlockerRim=FLinearColor(FColor(0xF2,0xF2,0xF2));
    inline const FLinearColor MapRamp=FLinearColor(FColor(0x7D,0x6E,0x49));
    inline const FLinearColor MapRampChevron=FLinearColor(FColor(0xE2,0xC9,0x86));
    inline const FLinearColor MapCaptureFill=FLinearColor(1.f,.84f,.30f,.16f);
    inline const FLinearColor MapCaptureRim=FLinearColor(1.f,.84f,.34f,.95f);
    inline const FLinearColor MapZoneFill=FLinearColor(.25f,.62f,1.f,.18f);
    inline const FLinearColor MapZoneRim=FLinearColor(.45f,.75f,1.f,.95f);
    inline const FLinearColor MapImageTint=FLinearColor(.34f,.34f,.36f);
    inline const FLinearColor MapHotspot=FLinearColor(1.f,.70f,.25f,.14f);
    inline const FLinearColor MapFootfall=FLinearColor(.72f,.72f,.70f);
    inline const FLinearColor MapOutline=FLinearColor(.22f,.24f,.25f);
    inline const FLinearColor MapFlagPole=FLinearColor(.94f,.94f,.90f);
    inline const FLinearColor MapRed=FLinearColor(.92f,.20f,.16f);
    inline const FLinearColor MapEliteCore=FLinearColor(1.f,.93f,.76f);
    inline const FLinearColor MapDorm=FLinearColor(.25f,.62f,1.f);
    inline const FLinearColor MapPaper=FLinearColor(.95f,.96f,.98f);
    inline const FLinearColor MapBossPoint=FLinearColor(.95f,.72f,.12f);
    inline const FLinearColor MapGreen=FLinearColor(.30f,.86f,.42f);
    inline const FLinearColor MapFighting=FLinearColor(1.f,.48f,.18f);
    inline const FLinearColor MapAlarm=FLinearColor(1.f,.32f,.28f,.95f);
    inline const FLinearColor MapCrate=FLinearColor(.55f,.36f,.16f);
    inline const FLinearColor MapGold=FLinearColor(1.f,.80f,.20f);
    inline const FLinearColor MapGoldSoft=FLinearColor(1.f,.80f,.20f,.95f);
    inline const FLinearColor MapGate=FLinearColor(.95f,.95f,.95f,.95f);
    inline const FLinearColor MapLocker=FLinearColor(.86f,.56f,.24f);
    inline const FLinearColor MapLockerOpen=FLinearColor(.98f,.92f,.78f);
    inline const FLinearColor MapBomb=FLinearColor(1.f,.30f,.10f);
    inline const FLinearColor MapPeddler=FLinearColor(.32f,.82f,.36f);
    inline const FLinearColor MapMember=FLinearColor(.98f,.84f,.30f);
    inline const FLinearColor MapEmerald=FLinearColor(FColor(0x10,0xB9,0x81));
    inline const FLinearColor MapNight=FLinearColor(FColor(0x0F,0x17,0x2A));

    // Menus.
    inline const FLinearColor LobbyPictureTint=FLinearColor(.36f,.35f,.36f);
}
