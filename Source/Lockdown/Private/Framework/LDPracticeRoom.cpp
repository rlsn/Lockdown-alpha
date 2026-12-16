#include "Framework/LDPracticeRoom.h"
#include "Development/LDDemoContentDefinitions.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

bool LDPracticeRoom::IsBudget(int64 Amount)
{
    if (Amount == UnlimitedBudget) { return true; }
    for (const int64 Level : BudgetLevels) { if (Amount == Level) { return true; } }
    return false;
}

bool LDPracticeRoom::BudgetGrantXP(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP, uint8 CurrentLevel,
    uint8 TargetLevel, int64& OutGrant)
{
    OutGrant = 0;
    // XPThresholds[i] is the cumulative XP of level i + 1 (level 1 at 0).
    if (TargetLevel < 1 || TargetLevel > Progression.MaxLevel || !Progression.XPThresholds.IsValidIndex(int32(TargetLevel) - 1)
        || CurrentXP < 0) { return false; }
    if (CurrentLevel >= TargetLevel) { return true; }
    const int64 Needed = Progression.XPThresholds[int32(TargetLevel) - 1];
    OutGrant = FMath::Max<int64>(0, Needed - CurrentXP);
    return true;
}

bool LDPracticeRoom::IsolatesHit(bool bDuel, bool bSourceHuman, bool bTargetHuman, bool bSameEntity)
{
    return !bDuel && bSourceHuman && bTargetHuman && !bSameEntity;
}

int64 LDPracticeRoom::RespawnWaitMs(bool bDuel, bool bHuman, int64 OrdinaryMs)
{
    return bDuel && bHuman ? DuelRespawnWaitMs : OrdinaryMs;
}

bool LDPracticeRoom::MonstersStandStill(ELDPracticeSparring Mode)
{
    return Mode == ELDPracticeSparring::Dummies;
}

bool LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring Mode)
{
    // The practice field is one flat support surface (ULDMapRegistry's test field): it has no bridge route and no delivery
    // ring for an emblem runner, so that mode stays refused rather than run without its objective rules.
    return Mode == ELDPracticeSparring::Dummies || Mode == ELDPracticeSparring::MonstersFightBack;
}

FString LDPracticeRoom::BudgetLabel(int64 Amount)
{
    if (Amount == UnlimitedBudget) { return TEXT("无限连招"); }
    return FString::Printf(TEXT("L%lld 实战校验"), Amount);
}

FString LDPracticeRoom::SparringLabel(ELDPracticeSparring Mode)
{
    switch (Mode)
    {
    case ELDPracticeSparring::Dummies: return TEXT("木桩");
    case ELDPracticeSparring::MonstersFightBack: return TEXT("野怪反击");
    case ELDPracticeSparring::EmblemRunner: return TEXT("模拟持章冲桥 AI");
    }
    return FString();
}

LDPracticeRoom::FOnBlockReset& LDPracticeRoom::OnBlockReset()
{
    static FOnBlockReset Event;
    return Event;
}

ALDPracticeRoomState::ALDPracticeRoomState()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetNetUpdateFrequency(10.f);
}

void ALDPracticeRoomState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDPracticeRoomState, Sparring);
    DOREPLIFETIME(ALDPracticeRoomState, bDuel);
    DOREPLIFETIME(ALDPracticeRoomState, ResetSerial);
}

const ALDPracticeRoomState* ALDPracticeRoomState::Find(const UWorld* World)
{
    if (!World) { return nullptr; }
    for (TActorIterator<ALDPracticeRoomState> It(const_cast<UWorld*>(World)); It; ++It)
    {
        if (IsValid(*It)) { return *It; }
    }
    return nullptr;
}
