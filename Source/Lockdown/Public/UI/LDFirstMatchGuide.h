#pragma once

#include "CoreMinimal.h"

struct FLDPublicMatchView;

// APP_SPEC §7 首局引导: while this machine has never finished a match, the HUD shows its one-line hints once each in
// that match (ULDHUD, through the personal lane). The flag lives in GameUserSettings ([Lockdown.FirstMatch] bFinished); the
// settings page resets it.
namespace LDFirstMatchGuide
{
// True while no match has been finished on this machine.
LOCKDOWN_API bool IsActive();
// The local client saw a match reach its results: the guide stops for good.
LOCKDOWN_API void MarkMatchFinished();
// Shows the guide again in the next match.
LOCKDOWN_API void Reset();

// P3-D 首局三幕, each one line of the personal lane (layer ②, keycap first, never a modal), once per match in this order of
// the match's beats: 1 PickCard after the R0 hotspot vote (pick a card for Q), 2 Points out of combat in F1 with points to
// spend (hold the stat key), 3 FinalTurf in the final's opening turf lock (kills score nothing; spray, carry, deliver).
enum class EAct : uint8 { None, PickCard, Points, FinalTurf };
// What the HUD sees this frame.
struct FActState
{
    // The personal lane has no other guide line up and no hotspot vote is open.
    bool bLaneFree=false;
    // The build page is open (or about to open by itself): no key to ask for.
    bool bPageOpen=false;
    // R0's build step with the hotspot vote behind it (BeatsOf).
    bool bOpeningPlanning=false;
    // F1 (the first timed field segment), alive and out of combat, with UnspentPoints to spend.
    bool bFirstField=false;
    bool bAlive=false;
    bool bInCombat=false;
    int64 UnspentPoints=0;
    // The final has begun and its turf is still locked (BeatsOf).
    bool bFinalTurfLocked=false;
};
// The match beats FActState reads from the public view: R0's build step after its vote (a vote was offered and is over),
// the first timed field segment, and the final's opening lock (started, the turf not open yet, no emblem out).
LOCKDOWN_API void BeatsOf(const FLDPublicMatchView& Public,FActState& State);
// The act to show now, or None; Told (a per-match mask, zero at the match's start) remembers each act shown.
LOCKDOWN_API EAct NextAct(const FActState& State,uint8& Told);
// The acts' lines with the current bindings: "[B] 挑牌装 Q 槽" (without the build key while the page is open), "按住 [C] 秒
// 加点凑门槛" and "终局杀人不算分！中心喷满拿章 → 送栈桥交够 N 枚封王" (N: the final's win score).
LOCKDOWN_API FString PickCardLine(const FString& BuildKey,const FString& SlotKey,bool bPageOpen);
LOCKDOWN_API FString PointsLine(const FString& StatKey);
LOCKDOWN_API FString FinalTurfLine(int32 WinScore);
}