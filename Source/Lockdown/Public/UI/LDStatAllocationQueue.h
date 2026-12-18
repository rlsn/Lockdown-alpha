#pragma once
#include "CoreMinimal.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDHUDModel.h"
struct FLDDemoContentDefinitions;

namespace LDStatSteps
{
    // A Shift click on a stat's add or take-back (the stat bar's "+", the build page's stat cells, the point ring) moves up to
    // ShiftBurst points in one go through the same AllocatePoints / Respec commands.
    inline constexpr int32 ShiftBurst=5;
    // The points one press moves: 0 when Limit (the free, allocated or staged points it may move) is none, else one, or with
    // Shift up to ShiftBurst and never past Limit.
    LOCKDOWN_API int32 ModifierStep(bool bShift,int64 Limit);
}

// The own stat allocation queue behind ULDStatBar, without widgets: per stat in the stats' design order it holds the points
// clicked and not yet sent (Queued, signed: + allocate / - refund), the points sent and not yet in the own view (InFlight) and
// a radial-menu hold's staged points (Draft). Bursts coalesce for 120ms (leading edge sends at once); refunds go out before
// allocations; each batch carries at most 255 points per stat; one request is in flight at a time and the next batch waits
// until the own view carries the applied build revision (or 5 s pass). The owner wires its world through Hooks.
class LOCKDOWN_API FLDStatAllocationQueue
{
public:
    struct FHooks
    {
        // Real seconds of the owner's world (0 without one).
        TFunction<double()> Now;
        // Whether the owner's current match, life and life phase still are the presented ones (unbound: true).
        TFunction<bool(uint32,uint32,ELDLifePhase)> OwnerCurrent;
        TFunction<void(bool& bShift,bool& bCtrl)> Modifiers;
        // Whether a build entry is bound, and the submit itself (0: refused with Reason).
        TFunction<bool()> CanSubmit;
        TFunction<uint64(const FLDBuildCommand&,ELDGrowthReason&)> Submit;
        // The id the next submit will receive; false when no source is bound.
        TFunction<bool(uint64&)> PeekRequestId;
        // A refusal line (with the refusal's cue), a request that ended without an answer, and a plain line.
        TFunction<void(const FString&)> Refuse;
        TFunction<void(const FString&)> NoResult;
        TFunction<void(const FString&)> Notify;
        TFunction<void(ELDBuildCommandKind)> AppliedCue;
        TFunction<void(const FLDBuildReceipt&)> AllocationApplied;
    };
    FHooks Hooks;

    // The first half of a present: match/life resets, the latest view (kept when bSame), the stat ids (once, from the first
    // catalog), the gate and the draft. Settle then retires an acknowledged batch and sends what is due.
    void Accept(const FLDProgressionView* View,bool bSame,uint32 Match,uint32 Life,LDProgression::EMatchStage Stage,
        ELDLifePhase LifePhase,const FLDDemoContentDefinitions* Content,bool bShown);
    void Settle();
    // Nothing waits to go or to be acknowledged: a repeated present changes nothing.
    bool IsIdle() const;
    bool AddAllocation(int32 Index,int32 RequestedCount,bool bStage);
    bool UndoStagedAllocation(int32 Index,int32 RequestedCount);
    // True when the draft went into the queue (and was flushed).
    bool FinishAllocationDraft(bool bCommit);
    bool Refund(int32 Index,int32 RequestedCount);
    bool CanAllocate(int32 Index) const;
    void Flush(bool bIgnoreWindow=false);
    void HandleSubmit(const FLDSubmitResult& Result);
    void HandleReceipt(const FLDBuildReceiptQueryResult& Result);

    bool Usable() const;
    int64 Available() const;
    int32 EffectivePoints(int32 Index) const;
    FLDProgressionView EffectiveView() const;
    int32 Waiting() const;
    int32 StagedTotal() const;
    int32 StagedPoints(int32 Index) const {return Draft.IsValidIndex(Index)?Draft[Index]:0;}
    // Queued plus in-flight points of the stat at Index.
    int32 PendingAt(int32 Index) const;
    int32 ResolveAllocateStep(int32 Index,int32 Points,int64 Free) const;
    // The stat's milestone points at Allocated: those plus its installed cards' points.
    int32 MilestonePoints(int32 Index,int32 Allocated) const;
    int32 ResolveRefundStep(int32 Index) const;
    FString PendingPrefix() const {return PendingKind==ELDBuildCommandKind::Respec?FString(TEXT("退点：")):FString(TEXT("加点："));}
    bool HasPendingRequest() const {return PendingRequest!=0;}
    int32 StatCount() const {return StatIds.Num();}
    FName StatId(int32 Index) const {return StatIds.IsValidIndex(Index)?StatIds[Index]:NAME_None;}
    const FLDProgressionView& PresentedView() const {return Latest;}
    uint32 PresentedMatch() const {return LatestMatch;}
    uint32 PresentedLife() const {return LatestLife;}
    LDProgression::EMatchStage PresentedStage() const {return LatestStage;}
    ELDLifePhase PresentedPhase() const {return LatestLifePhase;}
    const FLDDemoContentDefinitions* PresentedContent() const {return LatestContent;}
    const LDHUD::FBuildGateView& GetGate() const {return Gate;}
private:
    TArray<FName> StatIds;
    FLDProgressionView Latest;
    uint32 LatestMatch=0,LatestLife=0;
    LDProgression::EMatchStage LatestStage=LDProgression::EMatchStage::Closed;
    ELDLifePhase LatestLifePhase=ELDLifePhase::Unspawned;
    const FLDDemoContentDefinitions* LatestContent=nullptr;
    LDHUD::FBuildGateView Gate;
    // Per stat in design order: signed delta (+allocate / -refund) coalesced locally, and sent delta not yet in own view.
    TArray<int32> Queued;
    TArray<int32> InFlight;
    // Positive deltas for the current radial-menu hold. Only release moves them to the submission queue.
    TArray<int32> Draft;
    uint64 PendingRequest=0;
    // The kind of the request in flight (AllocatePoints or Respec): its lines say 加点 or 退点.
    ELDBuildCommandKind PendingKind=ELDBuildCommandKind::None;
    uint32 Answers=0;
    // An applied allocation/respec waits for the own view to carry this build revision before the next batch goes out.
    uint64 AwaitRevision=0;
    double AwaitSince=0;
    double LastBatchSentAt=-1.;
    double NowSeconds() const;
    void ReadModifiers(bool& bShift,bool& bCtrl) const;
    void Refuse(const FString& Why) const;
    void DropWaiting();
    bool Send(FLDBuildCommand Command);
    void ShowFinal(const FLDBuildReceipt& Receipt);
};
