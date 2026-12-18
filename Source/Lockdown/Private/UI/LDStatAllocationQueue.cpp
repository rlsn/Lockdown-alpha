#include "UI/LDStatAllocationQueue.h"
#include "Core/LDLog.h"
#include "Combat/LDMilestones.h"
#include "UI/LDTerms.h"
#include "Development/LDDemoContentDefinitions.h"

namespace
{
constexpr double StatQueueCoalesceSeconds=.12;
// An applied allocation that never shows in the own view stops holding the next one back after this long.
constexpr double StatQueueAwaitTimeout=5.;
int32 StatQueueSum(const TArray<int32>& Counts){int32 Total=0;for(const int32 Count:Counts){Total+=Count;}return Total;}
int32 StatQueueAbsSum(const TArray<int32>& Counts){int32 Total=0;for(const int32 Count:Counts){Total+=FMath::Abs(Count);}return Total;}
}

int32 LDStatSteps::ModifierStep(bool bShift,int64 Limit)
{
    if(Limit<=0){return 0;}
    return bShift?int32(FMath::Min<int64>(Limit,ShiftBurst)):1;
}

double FLDStatAllocationQueue::NowSeconds() const{return Hooks.Now?Hooks.Now():0.;}
void FLDStatAllocationQueue::ReadModifiers(bool& bShift,bool& bCtrl) const
{
    bShift=false;bCtrl=false;
    if(Hooks.Modifiers){Hooks.Modifiers(bShift,bCtrl);}
}
void FLDStatAllocationQueue::Refuse(const FString& Why) const{if(Hooks.Refuse){Hooks.Refuse(Why);}}

void FLDStatAllocationQueue::Accept(const FLDProgressionView* View,bool bSame,uint32 Match,uint32 Life,LDProgression::EMatchStage Stage,
    ELDLifePhase LifePhase,const FLDDemoContentDefinitions* Content,bool bShown)
{
    // Another match's answers never reach this one: its waiting points end with it.
    if(Match!=LatestMatch){PendingRequest=0;AwaitRevision=0;LastBatchSentAt=-1.;Queued.Reset();InFlight.Reset();}
    if(Match!=LatestMatch||Life!=LatestLife||LifePhase!=LatestLifePhase){Draft.Reset();Queued.Reset();}
    LatestMatch=Match;LatestLife=Life;
    if(!bSame){Latest=View?*View:FLDProgressionView();}
    LatestStage=Stage;LatestLifePhase=LifePhase;LatestContent=Content;
    // The stat ids come once from the catalog this process plays; a hot reload changes numbers only, never the ids.
    if(LatestContent&&StatIds.IsEmpty())
    {
        for(const FLDDemoStatDefinition* Stat:LatestContent->StatsInDesignOrder()){StatIds.Add(FName(*Stat->Id));}
    }
    Queued.SetNumZeroed(StatIds.Num());InFlight.SetNumZeroed(StatIds.Num());
    Gate=Usable()?LDHUD::BuildGate(Stage,LifePhase):LDHUD::FBuildGateView();
    if(!bShown||!Gate.bCanAllocate){Draft.Reset();}
}
void FLDStatAllocationQueue::Settle()
{
    // The last applied allocation is in the view (or never arrived): its points stop counting as waiting.
    bool bJustAcknowledged=false;
    if(AwaitRevision!=0&&(Latest.BuildRevision>=AwaitRevision||NowSeconds()-AwaitSince>StatQueueAwaitTimeout))
    {
        if(Latest.BuildRevision<AwaitRevision){UE_LOG(LogLDUI,Warning,TEXT("LD_HUD_STAT_VIEW_LATE The own view did not carry the applied allocation within %.0f s."),StatQueueAwaitTimeout);}
        else{bJustAcknowledged=true;}
        AwaitRevision=0;for(int32& Count:InFlight){Count=0;}
    }
    Flush(bJustAcknowledged);
}
bool FLDStatAllocationQueue::IsIdle() const{return PendingRequest==0&&AwaitRevision==0&&StatQueueAbsSum(Queued)==0;}

bool FLDStatAllocationQueue::Usable() const
{
    if(Hooks.OwnerCurrent&&!Hooks.OwnerCurrent(LatestMatch,LatestLife,LatestLifePhase)){return false;}
    return Latest.bValid&&LatestMatch!=0&&Latest.Generation==LatestMatch&&Latest.Life==LatestLife&&LatestContent
        &&!StatIds.IsEmpty()&&Latest.StatPoints.Num()==StatIds.Num();
}
int64 FLDStatAllocationQueue::Available() const
{
    return FMath::Max<int64>(0,Latest.UnspentPoints-StatQueueSum(Queued)-StatQueueSum(InFlight));
}
int32 FLDStatAllocationQueue::EffectivePoints(int32 Index) const
{
    if(!StatIds.IsValidIndex(Index)){return 0;}
    const int32 Base=LDHUD::StatPointsOf(Latest,StatIds[Index]);
    return FMath::Max(0,Base+PendingAt(Index));
}
int32 FLDStatAllocationQueue::PendingAt(int32 Index) const
{
    return (Queued.IsValidIndex(Index)?Queued[Index]:0)+(InFlight.IsValidIndex(Index)?InFlight[Index]:0);
}
FLDProgressionView FLDStatAllocationQueue::EffectiveView() const
{
    FLDProgressionView Out=Latest;
    Out.StatPoints.Reset();
    for(int32 Idx=0;Idx<StatIds.Num();++Idx)
    {
        const int32 Eff=EffectivePoints(Idx);
        if(Eff>0){Out.StatPoints.Add({StatIds[Idx],Eff});}
    }
    return Out;
}
int32 FLDStatAllocationQueue::Waiting() const{return StatQueueAbsSum(Queued)+StatQueueAbsSum(InFlight);}
int32 FLDStatAllocationQueue::StagedTotal() const{return StatQueueSum(Draft);}

int32 FLDStatAllocationQueue::MilestonePoints(int32 Index,int32 Allocated) const
{
    if(!StatIds.IsValidIndex(Index)||!LatestContent){return Allocated;}
    ELDMilestoneStat Stat=ELDMilestoneStat::Count;
    if(!LDMilestones::StatOf(StatIds[Index].ToString(),Stat)){return Allocated;}
    int32 Cards=0;
    for(const FLDCardInstanceView& Card:Latest.Cards)
    {
        LDMilestones::FStatPoints One;
        if(Card.IsInstalled()&&LDMilestones::AddCard(One,*LatestContent,Card.DefinitionId)){Cards+=One.Of(Stat);}
    }
    return Allocated+Cards;
}
int32 FLDStatAllocationQueue::ResolveAllocateStep(int32 Index,int32 Points,int64 Free) const
{
    if(!StatIds.IsValidIndex(Index)||!LatestContent){return 1;}
    if(Free<=0){return 1;}
    bool bShift=false,bCtrl=false;
    ReadModifiers(bShift,bCtrl);
    if(bCtrl)
    {
        // Up to the stat's next milestone tier (installed cards' points count).
        const FLDDemoMilestoneParameters& M=LatestContent->Parameters.Milestone;
        const int32 Total=MilestonePoints(Index,Points);
        const int64 Next=LDMilestones::Threshold(M,FMath::Min(LDMilestones::TierFor(M,Total)+1,LDMilestones::TopTier));
        const int64 Needed=Next>Total?Next-Total:1;
        return int32(FMath::Min<int64>(Free,Needed));
    }
    if(bShift)
    {
        return LDStatSteps::ModifierStep(true,Free);
    }
    return 1;
}
int32 FLDStatAllocationQueue::ResolveRefundStep(int32 Index) const
{
    if(!StatIds.IsValidIndex(Index)){return 1;}
    const int32 Current=EffectivePoints(Index);
    if(Current<=0){return 1;}
    bool bShift=false,bCtrl=false;
    ReadModifiers(bShift,bCtrl);
    return LDStatSteps::ModifierStep(bShift,Current);
}

bool FLDStatAllocationQueue::CanAllocate(int32 Index) const
{
    return Usable()&&StatIds.IsValidIndex(Index)&&Gate.bCanAllocate&&Available()>0
        &&EffectivePoints(Index)<MAX_uint8;
}
bool FLDStatAllocationQueue::AddAllocation(int32 Index,int32 RequestedCount,bool bStage)
{
    const auto Refused=[this](const FString& Why){Refuse(FString(TEXT("加点："))+Why);return false;};
    if(!Usable()){return Refused(TEXT("属性数据同步中。"));}
    if(!StatIds.IsValidIndex(Index)){return false;}
    if(!Gate.bCanAllocate){return Refused(Gate.AllocateBlocked);}
    const int64 Free=Available()-(bStage?StagedTotal():0);
    if(Free<=0){return Refused(TEXT("没有属性点了。"));}
    const int32 Points=EffectivePoints(Index)+(bStage?StagedPoints(Index):0);
    const int32 Room=MAX_uint8-Points;
    if(Room<=0){return Refused(TEXT("这一项加不下了。"));}
    const int32 Step=FMath::Clamp(RequestedCount>0?RequestedCount:ResolveAllocateStep(Index,Points,Free),1,int32(FMath::Min<int64>(Free,Room)));
    if(bStage)
    {
        Draft.SetNumZeroed(StatIds.Num());
        Draft[Index]+=Step;
        return true;
    }
    Queued[Index]+=Step;
    Flush();
    return true;
}
bool FLDStatAllocationQueue::UndoStagedAllocation(int32 Index,int32 RequestedCount)
{
    const int32 Staged=StagedPoints(Index);
    if(!Usable()||Staged<=0){return false;}
    bool bShift=false,bCtrl=false;
    ReadModifiers(bShift,bCtrl);
    Draft[Index]-=RequestedCount>0?FMath::Min(RequestedCount,Staged):LDStatSteps::ModifierStep(bShift,Staged);
    return true;
}
bool FLDStatAllocationQueue::FinishAllocationDraft(bool bCommit)
{
    const TArray<int32> Points=MoveTemp(Draft);
    const int32 Total=StatQueueSum(Points);
    if(!bCommit||Total==0||!Usable()||!Gate.bCanAllocate){return false;}
    bool bFits=Total<=Available();
    for(int32 Index=0;bFits&&Index<Points.Num();++Index)
    {
        bFits=Points[Index]==0||EffectivePoints(Index)+Points[Index]<=MAX_uint8;
    }
    if(!bFits)
    {
        Refuse(TEXT("加点：没有提交：属性点已变化。"));
        return false;
    }
    for(int32 Index=0;Index<Points.Num();++Index){Queued[Index]+=Points[Index];}
    Flush(true);
    return true;
}
bool FLDStatAllocationQueue::Refund(int32 Index,int32 RequestedCount)
{
    const auto Refused=[this](const FString& Why){Refuse(FString(TEXT("退点："))+Why);return false;};
    if(!Usable()){return Refused(TEXT("属性数据同步中。"));}
    if(!StatIds.IsValidIndex(Index)){return false;}
    if(!Gate.bCanRespec){return Refused(Gate.RespecBlocked);}
    const int32 Current=EffectivePoints(Index);
    if(Current<=0){return Refused(LDHUD::GrowthReasonText(ELDGrowthReason::NothingToRespec));}
    const int32 Step=FMath::Clamp(RequestedCount>0?RequestedCount:ResolveRefundStep(Index),1,Current);
    Queued[Index]-=Step;
    Flush();
    return true;
}

void FLDStatAllocationQueue::Flush(bool bIgnoreWindow)
{
    // Leading-edge + 120ms trailing coalescing: first click sends immediately; rapid bursts within 120ms or while a request
    // is in flight coalesce locally with optimistic UI and send as one authoritative batch.
    if(PendingRequest||AwaitRevision!=0||StatQueueAbsSum(Queued)==0||!Usable()){return;}
    uint64 NextRequest=0;
    if(Hooks.PeekRequestId&&Hooks.PeekRequestId(NextRequest)&&NextRequest==0){return;}
    const double SentAt=NowSeconds();
    if(!bIgnoreWindow&&SentAt>0.&&LastBatchSentAt>=0.&&SentAt-LastBatchSentAt<StatQueueCoalesceSeconds){return;}
    bool bHasPositive=false,bHasNegative=false;
    for(const int32 Delta:Queued){if(Delta>0){bHasPositive=true;}else if(Delta<0){bHasNegative=true;}}
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    // Dispatch refunds BEFORE allocations so pending refunds raise UnspentPoints and BuildRevision before any allocation
    // funded by those refunded points goes out; cap each refund batch at MAX_uint8 (255) and retain any owned remainder.
    if(bHasNegative)
    {
        if(!Gate.bCanRespec){Refuse(FString(TEXT("退点："))+Gate.RespecBlocked);DropWaiting();return;}
        FLDBuildCommand Command;Command.Kind=ELDBuildCommandKind::Respec;
        for(int32 Index=0;Index<StatIds.Num();++Index)
        {
            if(!StatOrder.IsValidIndex(Index)||Latest.StatPoints[Index].StatId!=FName(*StatOrder[Index]->Id))
            {
                Refuse(TEXT("退点：没有提交：属性数据与内容目录不一致。"));
                DropWaiting();return;
            }
            const int32 MaxOwned=LDHUD::StatPointsOf(Latest,StatIds[Index]);
            Queued[Index]=FMath::Max(Queued[Index],-MaxOwned);
            const int32 RefundCount=FMath::Clamp(-Queued[Index],0,FMath::Min(MaxOwned,int32(MAX_uint8)));
            Command.PointCounts.Add(uint8(RefundCount));
        }
        bool bAny=false;
        for(const uint8 C:Command.PointCounts){bAny|=C>0;}
        if(!bAny)
        {
            for(int32& Delta:Queued){if(Delta<0){Delta=0;}}
            if(!bHasPositive){return;}
        }
        else
        {
            for(int32 Index=0;Index<StatIds.Num();++Index)
            {
                const int32 RefundCount=int32(Command.PointCounts[Index]);
                if(RefundCount>0)
                {
                    InFlight[Index]-=RefundCount;
                    Queued[Index]+=RefundCount;
                }
            }
            LastBatchSentAt=SentAt;
            Send(Command);
            return;
        }
    }
    if(bHasPositive)
    {
        if(!Gate.bCanAllocate){Refuse(FString(TEXT("加点："))+Gate.AllocateBlocked);DropWaiting();return;}
        FLDBuildCommand Command;Command.Kind=ELDBuildCommandKind::AllocatePoints;
        for(int32 Index=0;Index<StatIds.Num();++Index)
        {
            if(!StatOrder.IsValidIndex(Index)||Latest.StatPoints[Index].StatId!=FName(*StatOrder[Index]->Id))
            {
                Refuse(TEXT("加点：没有提交：属性数据与内容目录不一致。"));
                DropWaiting();return;
            }
            const int32 SendCount=FMath::Clamp(Queued[Index],0,int32(MAX_uint8));
            Command.PointCounts.Add(uint8(SendCount));
        }
        for(int32 Index=0;Index<StatIds.Num();++Index)
        {
            if(Queued[Index]>0){const int32 SentCount=FMath::Min(Queued[Index],int32(MAX_uint8));InFlight[Index]+=SentCount;Queued[Index]-=SentCount;}
        }
        LastBatchSentAt=SentAt;
        Send(Command);
        return;
    }
}
void FLDStatAllocationQueue::DropWaiting()
{
    for(int32& Count:Queued){Count=0;}
    for(int32& Count:InFlight){Count=0;}
    AwaitRevision=0;
}
bool FLDStatAllocationQueue::Send(FLDBuildCommand Command)
{
    if(!Hooks.CanSubmit||!Hooks.Submit||!Hooks.CanSubmit())
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_STAT_SUBMIT_UNAVAILABLE The growth build entry is not connected to the stat bar."));
        DropWaiting();
        Refuse(TEXT("没有提交：成长入口不可用。"));
        return false;
    }
    Command.ExpectedBuildRevision=Latest.BuildRevision;Command.CatalogDigest=Latest.CatalogDigest;
    PendingKind=Command.Kind;
    // A Listen Host answers inside the submit call, so the pending entry is keyed to the id it will receive first.
    uint64 Expected=0;
    if(!Hooks.PeekRequestId||!Hooks.PeekRequestId(Expected)){Expected=0;}
    const uint32 Before=Answers;PendingRequest=Expected;
    ELDGrowthReason Reason=ELDGrowthReason::None;
    const uint64 Request=Hooks.Submit(Command,Reason);
    if(!Request)
    {
        if(PendingRequest==Expected){PendingRequest=0;}
        DropWaiting();
        const FString Why=LDHUD::GrowthReasonText(Reason);
        Refuse(PendingPrefix()+TEXT("没有提交：")+(Why.IsEmpty()?FString(TEXT("原因未知")):Why));
        return false;
    }
    if(Answers==Before){PendingRequest=Request;}
    return true;
}
void FLDStatAllocationQueue::ShowFinal(const FLDBuildReceipt& Receipt)
{
    const uint64 Request=PendingRequest;
    PendingRequest=0;
    if(Receipt.Header.Outcome==ELDReceiptOutcome::Applied)
    {
        // Applied points count as waiting until the own view carries them; then the queued ones follow.
        AwaitRevision=Receipt.Header.Revisions.bHasBuild?Receipt.Header.Revisions.BuildRevision:Latest.BuildRevision+1;
        AwaitSince=NowSeconds();
        if(Hooks.AllocationApplied&&LDHUD::AppliedStatFeedback(Receipt,LatestMatch,LatestLife,Request,StatIds.Num()))
        {Hooks.AllocationApplied(Receipt);}
        // A single-stat refund names what came back (a respec's own line, FB-04).
        if(Receipt.Kind==ELDBuildCommandKind::Respec&&Receipt.PointsRefunded>0&&Hooks.AppliedCue){Hooks.AppliedCue(Receipt.Kind);}
        if(Receipt.Kind==ELDBuildCommandKind::Respec&&Receipt.PointsRefunded>0&&Hooks.Notify)
        {Hooks.Notify(LDTerms::StatRefunded(Receipt.PointsRefunded,Receipt.UnspentPointsAfter));}
        // An allocation names each stat it raised and what is left, like the refund's line.
        if(Receipt.Kind==ELDBuildCommandKind::AllocatePoints&&Hooks.Notify&&LatestContent)
        {
            const TArray<const FLDDemoStatDefinition*> Design=LatestContent->StatsInDesignOrder();
            TArray<FString> Gains;
            for(int32 Index=0;Index<Receipt.PointsSpent.Num()&&Index<Design.Num();++Index)
            {
                if(Receipt.PointsSpent[Index]==0||!Design[Index]){continue;}
                const FString StatTitle=LDHUD::StatRow(*Design[Index],0,LatestContent).Name;
                Gains.Add(FString::Printf(TEXT("%s +%d"),StatTitle.IsEmpty()?*Design[Index]->Id:*StatTitle,int32(Receipt.PointsSpent[Index])));
            }
            if(!Gains.IsEmpty())
            {Hooks.Notify(FString::Printf(TEXT("加点了 · %s，手上 %lld 属性点"),*FString::Join(Gains,TEXT("、")),Receipt.UnspentPointsAfter));}
        }
        return;
    }
    DropWaiting();
    Refuse((Receipt.Kind==ELDBuildCommandKind::Respec?FString(TEXT("退点：")):FString(TEXT("加点：")))+LDHUD::BuildReceiptText(Receipt,LatestContent));
}
// The pending entry clears exactly when the controller releases its in-flight request (like the storage's).
void FLDStatAllocationQueue::HandleSubmit(const FLDSubmitResult& Result)
{
    if(Result.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.RequestId!=PendingRequest||Result.Generation!=LatestMatch){return;}
    ++Answers;
    const auto NoResult=[this](const TCHAR* Why){if(Hooks.NoResult){Hooks.NoResult(Why);}};
    switch(Result.Status)
    {
    case ELDAdmissionStatus::AcceptedPending: return;
    case ELDAdmissionStatus::AdmissionRejected:
        if(Result.bSequenceReserved){return;}
        PendingRequest=0;DropWaiting();
        Refuse(PendingPrefix()+TEXT("没有受理：")+LDHUD::GrowthReasonText(LDGrowthWire::Reason(Result.Reason)));
        return;
    case ELDAdmissionStatus::Final:
        if(Result.bHasBuildReceipt){ShowFinal(Result.BuildReceipt);return;}
        PendingRequest=0;DropWaiting();
        NoResult(TEXT("请求已结束。"));
        return;
    default:
        NoResult(TEXT("无法识别服务器的答复。"));
        return;
    }
}
void FLDStatAllocationQueue::HandleReceipt(const FLDBuildReceiptQueryResult& Result)
{
    if(Result.Query.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.Query.RequestId!=PendingRequest||Result.Query.Generation!=LatestMatch){return;}
    ++Answers;
    const auto NoResult=[this](const TCHAR* Why){if(Hooks.NoResult){Hooks.NoResult(Why);}};
    switch(Result.Lookup)
    {
    case ELDReceiptLookup::Pending: return;
    case ELDReceiptLookup::Final:
        if(Result.bHasReceipt){ShowFinal(Result.Receipt);return;}
        PendingRequest=0;DropWaiting();
        NoResult(TEXT("回执缺少结果。"));
        return;
    case ELDReceiptLookup::ReceiptExpired:
        PendingRequest=0;DropWaiting();
        NoResult(TEXT("回执已过期。"));
        return;
    case ELDReceiptLookup::NotFound:
        NoResult(TEXT("服务器没有找到这次请求。"));
        return;
    default:
        NoResult(TEXT("回执查询无效。"));
        return;
    }
}
