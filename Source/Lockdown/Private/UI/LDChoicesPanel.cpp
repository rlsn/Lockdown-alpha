#include "UI/LDChoicesPanel.h"
#include "Core/LDLog.h"
#include "UI/LDHUDModel.h"
#include "UI/LDTerms.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Engine/World.h"

void ULDChoicesPanel::Tell(const FString& Text)
{
    if(!Text.IsEmpty()&&Notify){Notify(Text);}
}
void ULDChoicesPanel::OpenPanel()
{
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen())
    {PC->BuildBlueprints->ToggleViewer();}
    bOpen=true;Fold.Opened(false,UiNow());
}
bool ULDChoicesPanel::ClosePanel()
{
    // Closing only closes the ring: the offers and any submitted request keep their state.
    bOpen=false;bFinalFeedbackAllowed=false;
    Fold.Closed();Refresh();return true;
}
bool ULDChoicesPanel::IsServiceShown() const
{
    // Only a rest's build windows (build and settlement/payout) offer the rest services; the locked steps and the return take them away.
    return bOpen&&LatestStage==LDProgression::EMatchStage::Rest;
}
double ULDChoicesPanel::UiNow() const{const UWorld* World=GetWorld();return World?World->GetRealTimeSeconds():0.;}
void ULDChoicesPanel::MarkOpenedAutomatically()
{
    if(!bOpen){return;}
    Fold.Opened(true,UiNow());
    UE_LOG(LogLDUI,Log,TEXT("LD_HUD_GROWTH_AUTO_OPEN The 构筑 tray opened for the opening card offer."));
}
void ULDChoicesPanel::UpdateFold(bool bOwnHit)
{
    if(bOwnHit){bFinalFeedbackAllowed=false;}
    // #222: only an automatic opening folds by itself; a ring the player opened stays, in combat and in a PK too.
    if(bOpen&&Fold.ShouldFold(UiNow(),IsEngaged(),bOwnHit))
    {
        UE_LOG(LogLDUI,Log,TEXT("LD_HUD_CHOICES_FOLDED %s"),bOwnHit?TEXT("own hit"):TEXT("automatic open timed out"));
        ClosePanel();
    }
}
bool ULDChoicesPanel::IsEngaged() const
{
    return PendingRequest!=0;
}
bool ULDChoicesPanel::Usable() const
{
    return Latest.bValid&&LatestMatch!=0&&Latest.Generation==LatestMatch&&Latest.Life==LatestLife;
}
bool ULDChoicesPanel::HasAvailableFinal() const
{
    return Usable()&&Latest.bFinalModPending
        &&(Latest.FinalModOptions.Num()==3||Latest.FinalModOptions.Num()==4);
}
void ULDChoicesPanel::Present(const FLDProgressionView& View,uint32 Match,uint32 Life,ELDLifePhase LifePhase,LDProgression::EMatchStage Stage,
    const FLDDemoContentDefinitions* Content,const LDHUD::FSlotKeys& Keys)
{
    SlotKeys=Keys;
    Latest=View;LatestMatch=Match;LatestLife=Life;LatestStage=Stage;LatestContent=Content;
    Gate=Usable()?LDHUD::BuildGate(Stage,LifePhase):LDHUD::FBuildGateView();
    Refresh();
}
void ULDChoicesPanel::Refresh()
{
    // The ring shows exactly the current view: the guards every command carries follow it.
    ShownFinalMod=HasAvailableFinal()?Latest.FinalModOfferId:FGuid();
    const bool bCards=Usable()&&Latest.bHasCardOffer&&!Latest.CardOffer.Options.IsEmpty();
    ShownCardOffer=bCards?Latest.CardOffer.OfferId:FGuid();ShownCardRevision=bCards?Latest.CardOffer.OfferRevision:0;
    ShownCardOptions=bCards?Latest.CardOffer.Options:TArray<FName>();
}
bool ULDChoicesPanel::CardOfferCommand(ELDBuildCommandKind Kind,FLDBuildCommand& Out)
{
    if(!Usable()||!Latest.bHasCardOffer||Latest.CardOffer.OfferId!=ShownCardOffer){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanCardOffer){Tell(TEXT("没有提交：")+Gate.CardOfferBlocked);return false;}
    Out=FLDBuildCommand();
    Out.Kind=Kind;Out.OfferId=ShownCardOffer;Out.OfferRevision=ShownCardRevision;
    return true;
}
bool ULDChoicesPanel::PickCardOffer(int32 Index)
{
    FLDBuildCommand Command;
    if(!ShownCardOptions.IsValidIndex(Index)||!CardOfferCommand(ELDBuildCommandKind::PickCard,Command)){return false;}
    const FName Id=ShownCardOptions[Index];
    if(!FLDDefinitionWire::Encode(Id,Command.Option)){Tell(TEXT("没有提交：这张牌的标识无效。"));return false;}
    // Installed in the same commit on its form's place when there is one and a slot is free; the library keeps it otherwise.
    FLDCardTarget Target;
    if(LatestContent&&!LDHUD::WorkshopFull(Latest,LatestContent)
        &&LDProgression::DefaultCardTarget(*LatestContent,LDProgression::BuildFromView(*LatestContent,Latest),Id,Target))
    {
        Command.bInstallIfPossible=true;Command.CardTarget=Target.Kind;Command.Element=Target.Element;
        if(!Target.Active.IsNone()&&!FLDDefinitionWire::Encode(Target.Active,Command.TargetDefinition)){Tell(TEXT("没有提交：技能标识无效。"));return false;}
    }
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    return Send(Command);
}
bool ULDChoicesPanel::PickCardOfferOn(int32 Index,uint8 SlotIndex)
{
    FLDBuildCommand Command;
    if(!ShownCardOptions.IsValidIndex(Index)||!CardOfferCommand(ELDBuildCommandKind::PickCard,Command)){return false;}
    const FName Id=ShownCardOptions[Index];
    const FName Active=LDHUD::ActiveInSlot(Latest,SlotIndex);
    if(Active.IsNone()){Tell(TEXT("没有提交：这个技能槽还没有技能。"));return false;}
    if(LatestContent)
    {
        const LDHUD::FCraftPreview Preview=LDHUD::CraftPreview(Id,Latest,LatestContent,LDHUD::FCardStats(),SlotKeys);
        const LDHUD::FCraftSlotPreview* Row=Preview.Slots.FindByPredicate([SlotIndex](const LDHUD::FCraftSlotPreview& Each){return Each.Slot==SlotIndex;});
        if(Preview.bBuild&&Row&&Row->Fit!=LDHUD::ECraftFit::Fits){Tell(TEXT("没有提交：")+Row->Reason);return false;}
    }
    if(!FLDDefinitionWire::Encode(Id,Command.Option)){Tell(TEXT("没有提交：这张牌的标识无效。"));return false;}
    Command.bInstallIfPossible=true;Command.CardTarget=ELDCardTargetKind::Skill;
    if(!FLDDefinitionWire::Encode(Active,Command.TargetDefinition)){Tell(TEXT("没有提交：技能标识无效。"));return false;}
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    return Send(Command);
}
bool ULDChoicesPanel::SetDelivery(uint8 SlotIndex,FName Row)
{
    if(!Usable()||SlotIndex>2||Row.IsNone()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanDeliver){Tell(TEXT("没有提交：")+Gate.DeliverBlocked);return false;}
    if(LDHUD::ActiveInSlot(Latest,SlotIndex)==Row){return false;}
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::SetDelivery;Command.Slot=SlotIndex;
    if(!FLDDefinitionWire::Encode(Row,Command.Option)){Tell(TEXT("没有提交：投送方式的标识无效。"));return false;}
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    return Send(Command);
}
bool ULDChoicesPanel::RerollCardOffer()
{
    FLDBuildCommand Command;
    if(!CardOfferCommand(ELDBuildCommandKind::RerollCards,Command)){return false;}
    if(Latest.CardRerolls<=0){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NoReroll));return false;}
    return Send(Command);
}
bool ULDChoicesPanel::SkipCardOffer()
{
    FLDBuildCommand Command;
    return CardOfferCommand(ELDBuildCommandKind::SkipCards,Command)&&Send(Command);
}
bool ULDChoicesPanel::ChooseFinalMod(int32 Index)
{
    if(!Usable()||!Latest.bFinalModPending||!Latest.FinalModOptions.IsValidIndex(Index)||Latest.FinalModOfferId!=ShownFinalMod){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanFinalMod){Tell(TEXT("没有提交：")+Gate.FinalModBlocked);return false;}
    const FName Option=Latest.FinalModOptions[Index];
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::FinalMod;Command.OfferId=ShownFinalMod;Command.Slot=FLDBuildCommand::AnySlot;
    if(!FLDDefinitionWire::Encode(Option,Command.Option)){Tell(TEXT("没有提交：终局改装标识无效。"));return false;}
    SubmittedFinal.DefinitionId=Option;
    bFinalFeedbackAllowed=bOpen;
    if(Send(Command)){return true;}
    SubmittedFinal=FLDFinalModSelection();bFinalFeedbackAllowed=false;return false;
}
FString ULDChoicesPanel::RespecRefusal() const
{
    if(!Gate.bCanRespec){return Gate.RespecBlocked;}
    int64 Allocated=0;for(const FLDStatPointsView& Row:Latest.StatPoints){Allocated+=FMath::Max(0,Row.Points);}
    return Allocated>0?FString():LDHUD::GrowthReasonText(ELDGrowthReason::NothingToRespec);
}
bool ULDChoicesPanel::Respec()
{
    if(!Usable()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    const FString Refusal=RespecRefusal();
    if(!Refusal.IsEmpty()){Tell(TEXT("没有提交：")+Refusal);return false;}
    FLDBuildCommand Command;
    Command.Kind=ELDBuildCommandKind::Respec;
    return Send(Command);
}
bool ULDChoicesPanel::IsShopOffered() const
{
    return bOpen&&Usable()&&LatestStage==LDProgression::EMatchStage::Rest&&Latest.Shop.bStocked;
}
bool ULDChoicesPanel::ShopCommand(ELDBuildCommandKind Kind,FLDBuildCommand& Out)
{
    if(!IsShopOffered()){return false;}
    if(PendingRequest){Tell(TEXT("上一个请求仍在处理中。"));return false;}
    if(!Gate.bCanShop){Tell(TEXT("没有提交：")+Gate.ShopBlocked);return false;}
    Out=FLDBuildCommand();Out.Kind=Kind;Out.OfferRevision=Latest.Shop.Revision;
    return true;
}
bool ULDChoicesPanel::BuyShopSlot(int32 Index)
{
    FLDBuildCommand Command;
    if(!Latest.Shop.Slots.IsValidIndex(Index)||!ShopCommand(ELDBuildCommandKind::ShopBuy,Command)){return false;}
    const FLDShopSlotView& Row=Latest.Shop.Slots[Index];
    if(Row.bSold){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::ShopSoldOut));return false;}
    if(Latest.UnspentPoints<Row.Price){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NotEnoughPoints));return false;}
    Command.Slot=uint8(Index);
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    return Send(Command);
}
bool ULDChoicesPanel::BuyShopSkillPoint()
{
    FLDBuildCommand Command;
    if(!ShopCommand(ELDBuildCommandKind::ShopBuy,Command)){return false;}
    const FLDShopView& Shop=Latest.Shop;
    if(Shop.SkillPointsBought>=Shop.SkillPointsMax){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::BuildCardLimit));return false;}
    if(Latest.UnspentPoints<Shop.SkillPointPrice){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NotEnoughPoints));return false;}
    Command.Slot=FLDBuildCommand::ShopSkillPointSlot;
    return Send(Command);
}
bool ULDChoicesPanel::RefreshShopShelf()
{
    FLDBuildCommand Command;
    if(!ShopCommand(ELDBuildCommandKind::ShopRefresh,Command)){return false;}
    if(Latest.UnspentPoints<Latest.Shop.RefreshPrice){Tell(TEXT("没有提交：")+LDHUD::GrowthReasonText(ELDGrowthReason::NotEnoughPoints));return false;}
    return Send(Command);
}
bool ULDChoicesPanel::Send(FLDBuildCommand Command)
{
    if(!SubmitBuild)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_GROWTH_SUBMIT_UNAVAILABLE The growth build entry is not connected to this panel."));
        Tell(TEXT("成长入口不可用，本次没有提交。"));return false;
    }
    Command.ExpectedBuildRevision=Latest.BuildRevision;Command.CatalogDigest=Latest.CatalogDigest;
    // A Listen Host answers inside the submit call, so the pending entry is keyed to the id it will receive first.
    const uint64 Expected=PeekRequestId?PeekRequestId():0;
    const uint32 Before=Answers;PendingRequest=Expected;ResultLine.Reset();
    ELDGrowthReason Reason=ELDGrowthReason::None;
    const uint64 Request=SubmitBuild(Command,Reason);
    if(!Request)
    {
        if(PendingRequest==Expected){PendingRequest=0;}
        const FString Why=LDHUD::GrowthReasonText(Reason);
        Tell(TEXT("没有提交：")+(Why.IsEmpty()?FString(TEXT("原因未知")):Why));
        Refresh();
        return false;
    }
    if(Answers==Before){PendingRequest=Request;}
    Refresh();
    return true;
}
void ULDChoicesPanel::FinishRequest()
{
    PendingRequest=0;
    SubmittedFinal=FLDFinalModSelection();bFinalFeedbackAllowed=false;
    Refresh();
    // Every result reaches the player as a toast, whether the ring is open or not.
    Tell(ResultLine);ResultLine.Reset();
}
void ULDChoicesPanel::ShowFinal(const FLDBuildReceipt& Receipt)
{
    ResultLine=LDHUD::BuildReceiptText(Receipt,LatestContent,SlotKeys);
    // The moments the receipt confirms get their cue: the final mod locked, a refusal.
    if(Receipt.Header.Outcome==ELDReceiptOutcome::Applied)
    {
        if(Receipt.Kind==ELDBuildCommandKind::FinalMod)
        {
            if(LDHUD::AppliedFinalFeedback(Receipt,LatestMatch,LatestLife,PendingRequest,SubmittedFinal.DefinitionId))
            {
                LDWidgets::PlayCue(this,ELDAudioCue::UIFinalLock);
                if(bFinalFeedbackAllowed&&FinalModApplied){FinalModApplied(Receipt,SubmittedFinal);}
            }
            else{UE_LOG(LogLDUI,Warning,TEXT("LD_UI_FINAL_RECEIPT_MISMATCH Receipt does not match the submitted final mod and life."));}
        }
    }
    else{LDWidgets::PlayCue(this,ELDAudioCue::UIReject);}
}
// The pending entry clears exactly when the controller releases its in-flight request: a final submit answer, an
// unreserved rejection, or a final/expired receipt. Other answers only explain the wait.
void ULDChoicesPanel::HandleSubmit(const FLDSubmitResult& Result)
{
    if(Result.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.RequestId!=PendingRequest||Result.Generation!=LatestMatch){return;}
    ++Answers;
    switch(Result.Status)
    {
    case ELDAdmissionStatus::AcceptedPending: return;
    case ELDAdmissionStatus::AdmissionRejected:
        ResultLine=TEXT("没有受理：")+LDHUD::GrowthReasonText(LDGrowthWire::Reason(Result.Reason));
        if(Result.bSequenceReserved){Tell(ResultLine);ResultLine.Reset();return;}
        break;
    case ELDAdmissionStatus::Final:
        if(Result.bHasBuildReceipt){ShowFinal(Result.BuildReceipt);}else{ResultLine=TEXT("请求已结束，请以当前状态为准。");}
        break;
    default: Tell(TEXT("无法识别服务器的答复，请以当前状态为准。"));return;
    }
    FinishRequest();
}
void ULDChoicesPanel::HandleReceipt(const FLDBuildReceiptQueryResult& Result)
{
    if(Result.Query.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.Query.RequestId!=PendingRequest||Result.Query.Generation!=LatestMatch){return;}
    ++Answers;
    switch(Result.Lookup)
    {
    case ELDReceiptLookup::Pending: return;
    case ELDReceiptLookup::Final:
        if(Result.bHasReceipt){ShowFinal(Result.Receipt);}else{ResultLine=TEXT("回执缺少结果，请以当前状态为准。");}
        break;
    case ELDReceiptLookup::ReceiptExpired: ResultLine=TEXT("回执已过期，请以当前状态为准。");break;
    case ELDReceiptLookup::NotFound: Tell(TEXT("服务器没有找到这次请求，请以当前状态为准。"));return;
    default: Tell(TEXT("回执查询无效，请以当前状态为准。"));return;
    }
    FinishRequest();
}
