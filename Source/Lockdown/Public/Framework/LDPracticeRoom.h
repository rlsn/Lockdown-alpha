#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "LDPracticeRoom.generated.h"

struct FLDDemoProgressionDefinition;
class UWorld;

// Phase 4 P4-C 后街练功场: the practice field's three player-facing toggles (ULDDevTestPanel's top strip), settled by the
// authority only in the practice field (ALDVFXTestGameMode); an ordinary room refuses every one of them (LDDevTest).
//  ① 无限连招 ⇄ L8 / L16 实战校验 (per player): zero cooldown and no momentum price, or the real level (the reward path's XP up
//    to that level, never down), the real cooldowns and the real 100 momentum bar.
//  ② 陪练 (room host): 木桩 (the monster dummies stand and take hits), 野怪反击 (they chase and strike back, the default) or
//    模拟持章冲桥 AI (one registered contender run by the opponent AI with the objective rules; refused until the practice map
//    has a bridge route and a delivery ring, see docs/systems/VISION_AND_UI.md).
//  ③ 一键复原街区 (room host: every breakable prop whole again and every human's cooldowns ready) ⇄ 好友斗牛 PK (room host:
//    the 1-3 humans may hurt one another; a human who dies stands again where he fell after DuelRespawnWaitMs, full).
UENUM()
enum class ELDPracticeSparring : uint8 { Dummies = 0, MonstersFightBack = 1, EmblemRunner = 2 };

namespace LDPracticeRoom
{
    // SetPracticeBudget's amounts: 0 无限连招, else the real-check level.
    constexpr int64 UnlimitedBudget = 0;
    constexpr int64 BudgetLevels[] = {8, 16};
    LOCKDOWN_API bool IsBudget(int64 Amount);
    // The XP the reward path grants to raise a contender at CurrentXP / CurrentLevel to TargetLevel (0 when already there or
    // above: levels never go down). False when TargetLevel is past the catalog's top level or its threshold is missing.
    LOCKDOWN_API bool BudgetGrantXP(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP, uint8 CurrentLevel,
        uint8 TargetLevel, int64& OutGrant);
    // Duel off: a human's effect never reaches another human (its own body and every non-human stay reachable).
    LOCKDOWN_API bool IsolatesHit(bool bDuel, bool bSourceHuman, bool bTargetHuman, bool bSameEntity);
    // 好友斗牛 PK: a human who dies stands again where he fell after this wait (the approved P4-C design), full; every other
    // death keeps its Ordinary wait.
    inline constexpr int64 DuelRespawnWaitMs = 1500;
    LOCKDOWN_API int64 RespawnWaitMs(bool bDuel, bool bHuman, int64 OrdinaryMs);
    // 木桩: the monster dummies take no hostile source (they stand and are hit); the other modes keep the camp rules.
    LOCKDOWN_API bool MonstersStandStill(ELDPracticeSparring Mode);
    // Whether the authority admits the mode now: the emblem runner needs the practice map's bridge route and delivery ring.
    LOCKDOWN_API bool IsSparringAvailable(ELDPracticeSparring Mode);
    // The strip's labels (player-facing, no digits beyond the level tags the design names).
    LOCKDOWN_API FString BudgetLabel(int64 Amount);
    LOCKDOWN_API FString SparringLabel(ELDPracticeSparring Mode);
    // 一键复原街区: raised on the authority after the reset commits, so each breakable prop of World can stand whole again
    // (ALDBreakableProp subscribes; the practice field is the only caller).
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnBlockReset, UWorld*);
    LOCKDOWN_API FOnBlockReset& OnBlockReset();
}

// The practice field's public room toggles, replicated to every member so each strip shows the same state. Spawned by
// ALDVFXTestGameMode at StartPlay and written only by it. Nothing private rides here (no build, point or cooldown, SC-06).
UCLASS(NotPlaceable)
class LOCKDOWN_API ALDPracticeRoomState : public AInfo
{
    GENERATED_BODY()
public:
    ALDPracticeRoomState();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    // The world's room state (null outside the practice field or before it replicates).
    static const ALDPracticeRoomState* Find(const UWorld* World);
    UPROPERTY(Replicated) ELDPracticeSparring Sparring = ELDPracticeSparring::MonstersFightBack;
    UPROPERTY(Replicated) bool bDuel = false;
    // How many 一键复原街区 resets committed in this field.
    UPROPERTY(Replicated) uint32 ResetSerial = 0;
};
