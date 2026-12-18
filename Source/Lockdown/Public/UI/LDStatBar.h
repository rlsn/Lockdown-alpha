#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDHUDModel.h"
#include "LDStatBar.generated.h"
class UBorder;
class UHorizontalBox;
class UImage;
class USizeBox;
class UTextBlock;
class ULDCommandButton;
class FLDDemoContentSnapshot;
struct FLDDemoContentDefinitions;
struct FLDCombatOwnerView;

namespace LDStatSteps
{
    // A Shift click on a stat's add or take-back (the stat bar's "+", the build page's stat cells, the point ring) moves up to
    // ShiftBurst points in one go through the same AllocatePoints / Respec commands.
    inline constexpr int32 ShiftBurst=5;
    // The points one press moves: 0 when Limit (the free, allocated or staged points it may move) is none, else one, or with
    // Shift up to ShiftBurst and never past Limit.
    LOCKDOWN_API int32 ModifierStep(bool bShift,int64 Limit);
}

// The own point-bought stats in the HUD band's identity block: one icon per stat in the stats' design order, its allocated
// points on the corner. Hovering a stat raises a "+" right above its icon while points are unspent; a click on it commits one
// point at once (no staging, no confirm). Clicks that come while an allocation is on its way, or while another build request
// holds the owner's single in-flight slot, are queued locally and sent together as the next AllocatePoints once the own view
// carries the previous one; nothing is predicted: the corner shows the view's points plus the waiting ones as "+n". The mouse
// wheel over a stat adds one point (up, like its "+") or, in a rest build window only, takes one back (down: a one-point
// Respec); on the field points only go in. The
// server decides every point; a refusal drops the waiting points and says why. The hovered stat's popup (the HUD's slot
// popup, Hovered) lists each attribute the stat raises with its current value and the gain of one point.
UCLASS()
class LOCKDOWN_API ULDStatBar : public UUserWidget
{
    GENERATED_BODY()
public:
    // Called on every HUD refresh. Stage and LifePhase judge what the server would refuse (LDHUD::BuildGate); Attributes are
    // the own projection's final rows (empty while none is published) for the popup's current values; bShown: the gameplay
    // HUD shows for the own match.
    void Present(const FLDProgressionView* View,uint32 Match,uint32 Life,LDProgression::EMatchStage Stage,ELDLifePhase LifePhase,
        const FLDDemoContentDefinitions* Content,const TArray<FLDCombatAttributeRowView>& Attributes,bool bShown,
        const FLDDemoContentSnapshot* ContentSnapshot=nullptr,const FLDCombatOwnerView* Combat=nullptr);
    // The "+" of the stat at Index (design order): queues points (Shift=+5, Ctrl=to its next milestone tier when Count<=0) and coalesces
    // rapid bursts within 120ms. False with a toast when refused locally (no data, closed stage, no unspent point left).
    bool Allocate(int32 Index,int32 RequestedCount=0);
    bool StageAllocation(int32 Index,int32 RequestedCount=0);
    // Takes staged points of the stat at Index back out of the draft: RequestedCount, else one (Shift: up to 5), never past
    // the staged ones. False when none is staged.
    bool UndoStagedAllocation(int32 Index,int32 RequestedCount=0);
    void FinishAllocationDraft(bool bCommit);
    int32 StagedPoints(int32 Index) const {return Draft.IsValidIndex(Index)?Draft[Index]:0;}
    int32 StagedTotal() const;
    // Whether Allocate(Index) would queue a point now; no notice (the held "+" asks before each repeat).
    bool CanAllocate(int32 Index) const;
    // Refunds points of the stat at Index back to unspent (Shift=-5 when Count<=0; rest build window only), coalesced smoothly.
    bool Refund(int32 Index,int32 RequestedCount=0);
    // The points Refund(Index) takes back now (Shift: up to 5), for a confirm that counts what will go.
    int32 RefundStep(int32 Index) const {return ResolveRefundStep(Index);}
    int32 EffectivePoints(int32 Index) const;
    // The last view with every stat at its effective points (queued and in-flight changes in).
    FLDProgressionView EffectiveView() const;
    int64 EffectiveUnspent() const {return Available();}
    // The content snapshot of the last present (the full build projection behind a stat's preview).
    const FLDDemoContentSnapshot* ContentSnapshot() const {return LatestSnapshot;}
    void FlushNow();
    // Sends queued points once their batching window allows (what each tick does): the HUD pumps it while the bar is not
    // on screen, so allocations from the workshop's "+" still leave (the bar sits in a flyout that is usually closed).
    void Pump(){Flush();}
    // The hovered stat's cell (its "+" and icon) with its popup lines, or null.
    const UWidget* Hovered(LDHUD::FActionDetailView& Out) const;
    void HandleSubmit(const FLDSubmitResult& Result);
    void HandleReceipt(const FLDBuildReceiptQueryResult& Result);
    bool HasPendingRequest() const {return PendingRequest!=0;}
    // Points clicked and not yet in the own view (queued or on their way).
    int32 Waiting() const;
    int32 StatCount() const {return Cells.Num();}
    // Probes: the "+" of the stat at Index, and a hover kept without a pointer (INDEX_NONE releases it).
    ULDCommandButton* PlusButton(int32 Index) const;
    // Probes and tests: the stat icon cell at Index (its box), or null.
    const UWidget* CellBox(int32 Index) const {const_cast<ULDStatBar*>(this)->Wake();return Cells.IsValidIndex(Index)?Cells[Index].Box:nullptr;}
    // A6: the icon cell of the stat whose milestone index (ELDMilestoneStat order) is MilestoneIndex, or null.
    UWidget* MilestoneCell(int32 MilestoneIndex) const;
    void PinHover(int32 Index){Wake();PinnedHover=Index;}
    virtual void SetVisibility(ESlateVisibility InVisibility) override;
    int32 HoverIndex() const {return HoveredIndex;}
    TFunction<uint64(const FLDBuildCommand&,ELDGrowthReason&)> SubmitBuild;
    TFunction<uint64()> PeekRequestId;
    TFunction<void(const FString&)> Notify;
    // Refusals (nothing was sent or the server turned it down); unbound, they go through Notify.
    TFunction<void(const FString&)> NotifyRefusal;
    void TellRefusal(const FString& Text) const;
    // A request that ended without an answer: its line, with the refusal's cue.
    void TellNoResult(const FString& Why) const;
    TFunction<void(const FLDBuildReceipt&)> AllocationApplied;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry,float DeltaSeconds) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event) override;
private:
    struct FCell
    {
        FName StatId;
        UWidget* Box=nullptr;
        UBorder* Face=nullptr;
        UImage* Picture=nullptr;
        UTextBlock* Glyph=nullptr;
        UTextBlock* Points=nullptr;
        ULDCommandButton* Plus=nullptr;
        FString AppliedIcon;
        int32 AppliedHover=-1;
    };
    UPROPERTY() TObjectPtr<UHorizontalBox> Row;
    UPROPERTY() TObjectPtr<UTextBlock> Syncing;
    // Every widget built for the cells, kept alive with the tree.
    UPROPERTY() TArray<TObjectPtr<UWidget>> Built;
    TArray<FCell> Cells;
    FLDProgressionView Latest;
    uint32 LatestMatch=0,LatestLife=0;
    const FLDDemoContentDefinitions* LatestContent=nullptr;
    const FLDDemoContentSnapshot* LatestSnapshot=nullptr;
    const FLDCombatOwnerView* LatestCombat=nullptr;
    TArray<FLDCombatAttributeRowView> LatestAttributes;
    LDHUD::FBuildGateView Gate;
    bool bShownNow=false;
    bool bLive=false;
    // The last Present's remaining inputs: a sample that repeats them all refreshes nothing.
    bool bPresented=false;
    bool bLatestView=false;
    LDProgression::EMatchStage LatestStage=LDProgression::EMatchStage::Closed;
    ELDLifePhase LatestLifePhase=ELDLifePhase::Unspawned;
    int32 HoveredIndex=INDEX_NONE;
    int32 PinnedHover=INDEX_NONE;
    // Per stat in design order: signed delta (+allocate / -refund) coalesced locally, and sent delta not yet in own view.
    TArray<int32> Queued;
    TArray<int32> InFlight;
    // Positive deltas for the current radial-menu hold. Only release moves them to the submission queue.
    TArray<int32> Draft;
    uint64 PendingRequest=0;
    // The kind of the request in flight (AllocatePoints or Respec): its lines say 加点 or 退点.
    ELDBuildCommandKind PendingKind=ELDBuildCommandKind::None;
    FString PendingPrefix() const {return PendingKind==ELDBuildCommandKind::Respec?FString(TEXT("退点：")):FString(TEXT("加点："));}
    uint32 Answers=0;
    // An applied allocation/respec waits for the own view to carry this build revision before the next batch goes out.
    uint64 AwaitRevision=0;
    double AwaitSince=0;
    double LastBatchSentAt=-1.;
    bool AddAllocation(int32 Index,int32 RequestedCount,bool bStage);
    int32 ResolveAllocateStep(int32 Index,int32 Points,int64 Free) const;
    // The stat's milestone points at Allocated: those plus its installed cards' points.
    int32 MilestonePoints(int32 Index,int32 Allocated) const;
    int32 ResolveRefundStep(int32 Index) const;
    bool Usable() const;
    int64 Available() const;
    void BuildCells();
    void Wake();
    int32 CellAt(const FVector2D& Position) const;
    void Refresh();
    void Flush(bool bIgnoreWindow=false);
    void DropWaiting();
    bool Send(FLDBuildCommand Command);
    void ShowFinal(const FLDBuildReceipt& Receipt);
    double UiNow() const;
};
