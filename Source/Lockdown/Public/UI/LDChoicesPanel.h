#pragma once
#include "CoreMinimal.h"
#include "UI/LDWidgets.h"
#include "UI/LDHUDModel.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchTimeline.h"
#include "LDChoicesPanel.generated.h"
struct FLDDemoContentDefinitions;

// The 构筑 command layer behind the build ring (ULDWorkshop draws every decision): the main panel the 构筑 key and the ring
// open and close (ULDUIRoot's Choices panel), and the owner of the card offer, delivery, final mod, respec and rest shop
// commands. Every command carries the guards of the latest own view (offer ids and revisions, the build stage and
// life phase), one request is in flight at a time, and every result and refusal reaches the HUD's toast (Notify). It draws
// nothing and is never added to a canvas.
UCLASS()
class LOCKDOWN_API ULDChoicesPanel : public ULDPanel
{
    GENERATED_BODY()
public:
    // Growth's owning-connection entry: returns the allocated request id, or 0 with a local refusal reason.
    TFunction<uint64(const FLDBuildCommand&,ELDGrowthReason&)> SubmitBuild;
    // The id the next build submit will receive (0 while one is in flight); a Listen Host answers inside the call.
    TFunction<uint64()> PeekRequestId;
    // Every result and refusal line (the HUD shows it as a toast).
    TFunction<void(const FString&)> Notify;
    // Called on every HUD refresh: the commands follow this view. Stage (the public match's build stage,
    // LDProgression::StageForPublic) and the life phase judge what the server would refuse. Keys: the key the HUD shows for
    // each Q/W/E slot; every line that names a slot uses it.
    void Present(const FLDProgressionView& View,uint32 Match,uint32 Life,ELDLifePhase LifePhase,LDProgression::EMatchStage Stage,
        const FLDDemoContentDefinitions* Content,const LDHUD::FSlotKeys& Keys);
    void HandleSubmit(const FLDSubmitResult& Result);
    void HandleReceipt(const FLDBuildReceiptQueryResult& Result);
    // In a rest's build window the open ring offers the rest services (respec, shop); the owning authority still admits
    // every command.
    bool IsServiceShown() const;
    // #198 rest services: respec sends at once and refuses locally with the reason it toasts.
    bool Respec();
    // The card offers (spec §6.4), each named by its id (the head or a banked batch): a pick takes the card, installed in the
    // same commit on its suggested place (LDProgression::DefaultCardTarget) when bInstall and one is free, else kept in the
    // library; a reroll redraws that batch.
    bool PickCard(const FGuid& Offer,int32 Index,bool bInstall,ELDDemoElement Element=ELDDemoElement::None);
    // The page's drag: the card at Index is picked and installed in the same commit on the skill in server slot Slot, or on
    // the body with BodySlot (an element card). A build card the slot cannot take (LDHUD::CraftPreview) is refused locally
    // with the reason it toasts.
    static constexpr uint8 BodySlot=0xFF;
    bool PickCardOn(const FGuid& Offer,int32 Index,uint8 Slot,ELDDemoElement Element=ELDDemoElement::None);
    // A4: the latest pick sent: its place among the batch's Options (left to right), the card and the element it went in with,
    // at FPlatformTime seconds (-1: none yet). The HUD's slot flight starts from that card's place in its colour.
    struct FPickNote
    {
        int32 Index=INDEX_NONE;
        int32 Options=0;
        FName Card;
        ELDDemoElement Element=ELDDemoElement::None;
        double At=-1.;
    };
    const FPickNote& LastPick() const {return Picked;}
    // The skill row's delivery strip: puts the crafted row Row into server slot Slot (SetDelivery), open whenever learning is.
    bool SetDelivery(uint8 Slot,FName Row);
    // The skill row's 攻击/非攻击 toggle: sets server slot Slot to 非攻击 (bNonAttack) or back (SetNonAttack), open whenever a
    // delivery change is.
    bool SetNonAttack(uint8 Slot,bool bNonAttack);
    bool RerollCards(const FGuid& Offer);
    // FB-07: the batch resolves without a card for CARDS.SkipPoints stat points (the reroll's rest/death window).
    bool SkipCards(const FGuid& Offer);
    // Spec §3.13 rest shop (a stocked shop in a rest while the ring is open): buying a slot, the skill point and a refresh send
    // at once, paid in unspent stat points. Each refuses locally with the reason it toasts.
    bool BuyShopSlot(int32 Index);
    bool BuyShopSkillPoint();
    bool RefreshShopShelf();
    // Spec §3.13 undo: reverts the last shelf purchase or card sale the view offers (FLDProgressionView::UndoKind).
    bool UndoLast();
    // The undo the HUD button offers now: the step's kind (None: no button) and its label.
    ELDBuildCommandKind UndoOffered(FString& OutLabel) const;
    virtual bool IsPanelOpen() const override {return bOpen;}
    // The 构筑 panel (the open build ring) is open.
    bool IsTrayOpen() const {return bOpen;}
    virtual void OpenPanel() override;
    virtual bool ClosePanel() override;
    bool HasPendingRequest() const {return PendingRequest!=0;}
    // The HUD opened the ring for the opening card offer (D10): it folds after a few seconds unless the player engages with it
    // (LDHUD::FChoicesFold).
    void MarkOpenedAutomatically();
    // Called on every HUD refresh with whether the own body was hit since the last one; folds an automatic opening when due.
    void UpdateFold(bool bOwnHit);
private:
    FLDProgressionView Latest;
    uint32 LatestMatch=0,LatestLife=0;
    LDProgression::EMatchStage LatestStage=LDProgression::EMatchStage::Closed;
    const FLDDemoContentDefinitions* LatestContent=nullptr;
    LDHUD::FSlotKeys SlotKeys;
    LDHUD::FBuildGateView Gate;
    uint64 PendingRequest=0;
    uint32 Answers=0;
    bool bOpen=false;
    LDHUD::FChoicesFold Fold;
    double UiNow() const;
    bool Usable() const;
    // A request in flight.
    bool IsEngaged() const;
    // The drawn offer Offer names in the latest view (the head or a banked batch).
    const FLDCardOfferView* OfferOf(const FGuid& Offer) const;
    // The guards every card offer command carries (the named batch's id and revision), or false with the toast.
    bool CardOfferCommand(ELDBuildCommandKind Kind,const FGuid& Offer,FLDBuildCommand& Out);
    bool IsShopOffered() const;
    bool ShopCommand(ELDBuildCommandKind Kind,FLDBuildCommand& Out);
    // Why a rest service is refused now: the gate's reason, then the local checks (unspent points, an outstanding offer,
    // nothing allocated); empty when it may be sent.
    FString RespecRefusal() const;
    bool Send(FLDBuildCommand Command);
    void ShowFinal(const FLDBuildReceipt& Receipt);
    void FinishRequest();
    // Toasts a result or refusal line (nothing for an empty one).
    void Tell(const FString& Text);
    // The latest result line, toasted when the request finishes.
    FString ResultLine;
    // A pick that asked to install on a full build: the card goes to the bag, and its receipt says so (FB-02).
    FName PickedToBag;
    FPickNote Picked;
    // The build revision an undo was sent from: the undo itself is no lapse of the undo (LDWorkshop::UndoLapsedLine).
    uint64 UndoSentRevision=0;
};
