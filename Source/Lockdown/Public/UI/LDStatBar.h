#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDHUDModel.h"
#include "UI/LDStatAllocationQueue.h"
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


// The own point-bought stats in the HUD band's identity block: one icon per stat in the stats' design order, its allocated
// points on the corner. Hovering a stat raises a "+" right above its icon while points are unspent; a click on it commits one
// point at once (no staging, no confirm). Clicks that come while an allocation is on its way, or while another build request
// holds the owner's single in-flight slot, are queued locally and sent together as the next AllocatePoints once the own view
// carries the previous one; nothing is predicted: the corner shows the view's points plus the waiting ones as "+n". The mouse
// wheel over a stat adds one point (up, like its "+") or, in a rest build window only, takes one back (down: a one-point
// Respec); on the field points only go in. The
// server decides every point; a refusal drops the waiting points and says why. The hovered stat's popup (the HUD's slot
// popup, Hovered) lists each attribute the stat raises with its current value and the gain of one point. The allocation
// business lives in FLDStatAllocationQueue; the bar only draws it, and builds its cells once it is first shown or probed.
UCLASS()
class LOCKDOWN_API ULDStatBar : public UUserWidget
{
    GENERATED_BODY()
public:
    ULDStatBar(const FObjectInitializer& ObjectInitializer);
    virtual void SetVisibility(ESlateVisibility InVisibility) override;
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
    int32 StagedPoints(int32 Index) const {return Queue.StagedPoints(Index);}
    int32 StagedTotal() const {return Queue.StagedTotal();}
    // Whether Allocate(Index) would queue a point now; no notice (the held "+" asks before each repeat).
    bool CanAllocate(int32 Index) const;
    // Refunds points of the stat at Index back to unspent (Shift=-5 when Count<=0; rest build window only), coalesced smoothly.
    bool Refund(int32 Index,int32 RequestedCount=0);
    // The points Refund(Index) takes back now (Shift: up to 5), for a confirm that counts what will go.
    int32 RefundStep(int32 Index) const {return Queue.ResolveRefundStep(Index);}
    int32 EffectivePoints(int32 Index) const {return Queue.EffectivePoints(Index);}
    // The last view with every stat at its effective points (queued and in-flight changes in).
    FLDProgressionView EffectiveView() const {return Queue.EffectiveView();}
    int64 EffectiveUnspent() const {return Queue.Available();}
    // The content snapshot of the last present (the full build projection behind a stat's preview).
    const FLDDemoContentSnapshot* ContentSnapshot() const {return LatestSnapshot;}
    void FlushNow();
    // Sends queued points once their batching window allows (what each tick does): the HUD pumps it while the bar is not
    // on screen, so allocations from the workshop's "+" still leave (the bar sits in a flyout that is usually closed).
    void Pump(){Queue.Flush();}
    // The hovered stat's cell (its "+" and icon) with its popup lines, or null.
    const UWidget* Hovered(LDHUD::FActionDetailView& Out) const;
    void HandleSubmit(const FLDSubmitResult& Result);
    void HandleReceipt(const FLDBuildReceiptQueryResult& Result);
    bool HasPendingRequest() const {return Queue.HasPendingRequest();}
    // Points clicked and not yet in the own view (queued or on their way).
    int32 Waiting() const {return Queue.Waiting();}
    int32 StatCount() const {return Queue.StatCount();}
    // Probes: the "+" of the stat at Index, and a hover kept without a pointer (INDEX_NONE releases it).
    ULDCommandButton* PlusButton(int32 Index) const;
    // Probes and tests: the stat icon cell at Index (its box), or null.
    const UWidget* CellBox(int32 Index) const;
    // A6: the icon cell of the stat whose milestone index (ELDMilestoneStat order) is MilestoneIndex, or null (also while never built).
    UWidget* MilestoneCell(int32 MilestoneIndex) const;
    void PinHover(int32 Index){Wake();PinnedHover=Index;}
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
    FLDStatAllocationQueue Queue;
    const FLDDemoContentSnapshot* LatestSnapshot=nullptr;
    const FLDCombatOwnerView* LatestCombat=nullptr;
    TArray<FLDCombatAttributeRowView> LatestAttributes;
    bool bShownNow=false;
    // The last Present's remaining inputs: a sample that repeats them all refreshes nothing.
    bool bPresented=false;
    bool bLatestView=false;
    // Set once the bar is shown, ticks or is probed: only then are its cells built and refreshed (the HUD keeps it collapsed).
    bool bLive=false;
    int32 HoveredIndex=INDEX_NONE;
    int32 PinnedHover=INDEX_NONE;
    bool AddAllocation(int32 Index,int32 RequestedCount,bool bStage);
    void Wake();
    void BuildCells();
    void Refresh();
    double UiNow() const;
};
