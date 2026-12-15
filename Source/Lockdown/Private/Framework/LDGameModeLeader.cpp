#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"

// D27 (#79) 上热搜: the pure FLDLeaderState names the leader at each refresh boundary; this file only gathers the
// committed levels, kill counts and current feet of the contenders still in the match.

int64 ALDGameMode::NextLeaderDueMs() const
{
    // #198: refreshes count field progress T; nothing is due while a rest pauses the field.
    return LeaderNotice.IsActive() && IsFieldRunning() ? FieldDueAuthorityMs(LeaderNotice.NextDueMs(GetFieldNowMs())) : MAX_int64;
}

bool ALDGameMode::AdvanceLeaderNotice(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !LeaderNotice.IsActive()
        || !Combat || !Development)
    {
        Error = TEXT("The leader notice requires the current RespawnsAndWorld permit, active rules, Combat and growth.");
        return false;
    }
    if (!IsFieldRunning()) { return true; }
    const int64 NowMs = Timeline.FieldMsAt(Permit.GetBoundary().AtMs);
    if (!LeaderNotice.IsRefreshDue(NowMs)) { return true; }
    TArray<LDAirdrop::FCandidate> Feet;
    Combat->ReadLivingContenderFeet(Feet);
    TArray<LDLeaderNotice::FCandidate> Candidates;
    for (const auto& Pair : Contenders)
    {
        const FLDContenderRecord& Record = Pair.Value;
        const FGuid Id = Record.Session;
        if (Record.bLeft || !Id.IsValid()) { continue; }
        const FLDGrowthBuild* Build = Development->FindBuild(Id);
        if (!Build) { continue; }
        LDLeaderNotice::FCandidate& Candidate = Candidates.AddDefaulted_GetRef();
        Candidate.Contender = Id;
        Candidate.Level = Build->Level;
        Candidate.Kills = Record.Kills;
        if (const LDAirdrop::FCandidate* Foot = Feet.FindByPredicate([&Id](const LDAirdrop::FCandidate& F) { return F.Contender == Id; }))
        {
            Candidate.bAlive = true;
            Candidate.FootCm = Foot->FootCm;
        }
    }
    const FGuid Before = LeaderNotice.Leader;
    if (LeaderNotice.Refresh(NowMs, Candidates)) { bPublicMatchDirty = true; }
    // Phase 2D: every trending contender's unbroken run (the leader, and the runner-up on a melon day) saves one bounty pool
    // point every LEADER.SurvivalPointSec; leaving the trending set or dying ends the run and empties the pool. Nobody is
    // paid for surviving any more: the pool goes to whoever ends the run (BountyPointsOf).
    for (auto It = TrendingRuns.CreateIterator(); It; ++It)
    {
        if (!LeaderNotice.IsTrending(It.Key())) { It.RemoveCurrent(); }
    }
    const int64 EveryMs = DemoContent ? DemoContent->Get().Parameters.LeaderSurvivalPointMs : 0;
    for (const FGuid& Id : {LeaderNotice.Leader, LeaderNotice.RunnerUp})
    {
        if (!Id.IsValid()) { continue; }
        FTrendingRun* Run = TrendingRuns.Find(Id);
        if (!Run) { TrendingRuns.Add(Id, {NowMs, 0}); continue; }
        const int32 Saved = LDLeaderNotice::SavedPool(Run->SinceMs, NowMs, EveryMs);
        if (Saved != Run->Counted)
        {
            Run->Counted = Saved;
            bPublicMatchDirty = true;
            UE_LOG(LogLDWorld, Display, TEXT("LD_BOUNTY_POOL contender=%s pool=%d field_t_ms=%lld"), *LDLog::Id(Id), Saved, NowMs);
        }
    }
    if (LeaderNotice.Leader != Before || LeaderNotice.Leader.IsValid())
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_LEADER_REFRESH index=%llu leader=%s field_t_ms=%lld"),
            LeaderNotice.RefreshIndex, *LeaderNotice.Leader.ToString(), NowMs);
    }
    return true;
}

int32 ALDGameMode::BountyPoolOf(const FGuid& Contender) const
{
    const FTrendingRun* Run = LeaderNotice.IsTrending(Contender) ? TrendingRuns.Find(Contender) : nullptr;
    const int64 EveryMs = DemoContent ? DemoContent->Get().Parameters.LeaderSurvivalPointMs : 0;
    if (!Run || EveryMs <= 0) { return 0; }
    return LDLeaderNotice::SavedPool(Run->SinceMs, GetFieldNowMs(), EveryMs);
}

int64 ALDGameMode::BountyPointsOf(const FLDDeathKey& Key) const
{
    const int32* Pool = BountyPools.Find(Key);
    if (!Pool || !DemoContent) { return 0; }
    const auto& P = DemoContent->Get().Parameters;
    return LDLeaderNotice::BountyPayout(*Pool, P.BountyPoints, P.BountyMaxPoints);
}
