#include "Combat/LDCombatDirector.h"
#include "Framework/LDVFXTestGameMode.h"

int32 ALDCombatDirector::ResetSkillTracks(TArray<FLDCombatTrack>& Tracks, int64 NowMs)
{
    int32 Reset = 0;
    for (FLDCombatTrack& Track : Tracks)
    {
        if (Track.ReadyAtMs > NowMs)
        {
            // Only the end moves: identity and the last duration stay, so a held source keeps its track.
            Track.ReadyAtMs = NowMs;
            ++Reset;
        }
    }
    return Reset;
}

bool ALDCombatDirector::SetUnlimitedSkills(const FGuid& Contender, bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    ALDGameMode* Mode = Core();
    if (!Mode || Mode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        Detail = TEXT("无限技能设置需要有效的战斗事务");
        return false;
    }
    const FLDContenderRecord* Member = Mode->FindContender(Contender);
    FLDCombatEntityRecord* Record = FindRecord(Contender);
    if (!Member || Member->Kind != ELDContenderKind::Human || !Record || Record->Kind != ELDVictimKind::Contender)
    {
        Detail = TEXT("只有参与战斗的真人玩家可以开启无限技能");
        return false;
    }
    if (bEnabled) { ResetSkillTracks(Record->Tracks, Permit.GetBoundary().AtMs); }
    Record->bUnlimitedSkills = bEnabled;
    MarkViewChanged(Contender);
    Detail = bEnabled ? TEXT("无限技能已开启") : TEXT("无限技能已关闭");
    return true;
}

bool ALDCombatDirector::SetTestDummyHealth(bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    const auto* Range = Cast<ALDVFXTestGameMode>(Core());
    if (!Range || Range->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        Detail = TEXT("假人生命设置需要测试关卡的有效事务");
        return false;
    }
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body = Pair.Value;
        // Contender dummies and the camps, which are the test field's monster dummies.
        if (Body.bPendingDeath || (Body.Victim.Kind != ELDVictimKind::CampMember && !Range->IsDummy(Body.Victim.EntityId))) { continue; }
        Body.bInfiniteDummyHealth = bEnabled;
        if (bEnabled && Body.Resources.HpP2 != Body.Resources.MaxHpP2)
        {
            Body.Resources.HpP2 = Body.Resources.MaxHpP2;
            ++Body.Resources.Revision;
            MarkViewChanged(Body.Victim.EntityId);
        }
    }
    Detail = bEnabled ? TEXT("假人无限血量已开启") : TEXT("假人无限血量已关闭");
    return true;
}

bool ALDVFXTestGameMode::SetDummyInfiniteHealth(bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (!Combat)
    {
        Detail = TEXT("测试关卡的战斗尚未就绪");
        return false;
    }
    if (!Combat->SetTestDummyHealth(bEnabled, Permit, Detail)) { return false; }
    if (bInfiniteDummyHealth != bEnabled)
    {
        bInfiniteDummyHealth = bEnabled;
        bLobbyDirty = true;
    }
    return true;
}
