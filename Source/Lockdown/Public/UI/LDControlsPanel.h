#pragma once
#include "CoreMinimal.h"
#include "UI/LDWidgets.h"
#include "UI/LDControlSettings.h"
#include "Styling/SlateTypes.h"
#include "LDControlsPanel.generated.h"
class UBorder;
class UOverlay;
class UTextBlock;
class UVerticalBox;
class USlider;
class ULDGameInstance;
// The settings page (VISION_AND_UI settings page; the popup kit's full page, menus redesign 2026-12-12). One shared page for the main
// menu, the lobby and the match: a vertical tab rail picks one category page at a time; every row shows its current value. Local
// preferences apply and save at once; VSync and quality stay a display draft until Apply. The title bar's small button is the
// local storage state (shown only while it needs an answer) and briefly the result of an action.
UCLASS()
class LOCKDOWN_API ULDControlsPanel : public ULDPanel
{
    GENERATED_BODY()
public:
    // Pages in tab order. Each keeps its own scroll position; switching pages keeps the display draft.
    enum class ECategory : uint8 {Display,Audio,Controls,Camera,Interface,Effects};
    static constexpr int32 CategoryCount=6;
    void Open();
    // True only when the panel actually closed; a capture, child confirmation or unapplied draft is handled instead.
    bool Close();
    void ForceClose();
    bool IsOpen() const {return bOpen;}
    ECategory GetCategory() const {return Category;}
    virtual bool IsPanelOpen() const override {return bOpen;}
    virtual void OpenPanel() override {Open();}
    virtual bool ClosePanel() override {return Close();}
    virtual bool HasChildConfirmation() const override;
    virtual bool CloseChildConfirmation() override;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry,const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry,const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual UWidget* FocusScope() const override;
    virtual UWidget* HitArea() const override;
private:
    // DisplayTrial: a window mode or resolution change just applied waits to be kept; unanswered it reverts by itself.
    enum class EChildConfirmation : uint8 {None,LocalReset,Recovery,CloseDraft,DisplayTrial};
    bool bOpen=false;
    ECategory Category=ECategory::Display;
    // The page whose defaults the open reset confirmation restores; switching pages dismisses that confirmation.
    ECategory ResetCategory=ECategory::Display;
    FName Capture;
    // The binding row that last ended a capture keeps its result line (changed, unchanged or refused) until the next capture.
    FName LastCapture;
    FString CaptureResult;
    bool bCaptureProblem=false;
    EChildConfirmation Child=EChildConfirmation::None;
    // A control to focus once a newly shown confirmation has been arranged (after the frame that showed it).
    FName PendingFocus;
    uint64 PendingFocusFrame=0;
    // A binding row whose result line just changed; it is scrolled fully into view again once that line has been laid out.
    UPROPERTY() TObjectPtr<UWidget> PendingRevealRow;
    uint64 PendingRevealFrame=0;
    // The last result shows in the title bar for a few seconds (longer for a problem); a plain result gives way on a page switch.
    bool bFeedbackProblem=false;
    // The result came from the display page (a failed display reset); the apply bar's next success answers it.
    bool bFeedbackFromDisplay=false;
    FString FeedbackMessage;
    double FeedbackUntil=0.;
    // Chosen options and switches that are on, by automation name; their painted faces read it.
    TSet<FName> ChosenOptions;
    UPROPERTY() TArray<TObjectPtr<UWidget>> Pages;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> RailTabs;
    // The result text of the title bar, inside the quiet outlined face shown when no storage action is offered.
    UPROPERTY() TObjectPtr<UTextBlock> Feedback;
    UPROPERTY() TObjectPtr<UWidget> FeedbackChip;
    UPROPERTY() TObjectPtr<UTextBlock> MatchNote;
    // The shade over the page that holds the child confirmations (each a kit dialog at the confirmation width).
    UPROPERTY() TObjectPtr<UWidget> ConfirmLayer;
    UPROPERTY() TObjectPtr<UWidget> ResetRows;
    UPROPERTY() TObjectPtr<UTextBlock> ResetPrompt;
    UPROPERTY() TObjectPtr<UWidget> RecoveryRows;
    UPROPERTY() TObjectPtr<UWidget> CloseRows;
    UPROPERTY() TObjectPtr<UTextBlock> CloseDraftPrompt;
    UPROPERTY() TObjectPtr<UWidget> TrialRows;
    UPROPERTY() TObjectPtr<UTextBlock> TrialPrompt;
    // The interface page's art-performance row (only in a match world, where the HUD that draws the readout exists).
    UPROPERTY() TObjectPtr<UWidget> ArtPerformanceRow;
    // The HUD's art-performance readout as this panel last switched it (off in every new world).
    bool bArtPerformance=false;
    // The display values before the change on trial, and when the trial reverts by itself (FPlatformTime seconds).
    FLDDisplaySettings TrialPrevious;
    double TrialEndsAt=0;
    // 应用并返回 started the trial: keeping it also closes the page.
    bool bCloseAfterTrial=false;
    // A revert applies the previous values through ApplyDisplay without starting another trial.
    bool bRevertingTrial=false;
    UPROPERTY() TObjectPtr<UVerticalBox> DisplayRows;
    UPROPERTY() TObjectPtr<UTextBlock> DisplayUnavailable;
    UPROPERTY() TObjectPtr<UWidget> DisplayBar;
    UPROPERTY() TObjectPtr<UTextBlock> DisplayFeedback;
    UPROPERTY() TObjectPtr<UTextBlock> WindowModeNote;
    UPROPERTY() TObjectPtr<UTextBlock> ResolutionNote;
    UPROPERTY() TObjectPtr<UTextBlock> FrameRateNote;
    UPROPERTY() TObjectPtr<UTextBlock> VSyncNote;
    UPROPERTY() TObjectPtr<UTextBlock> QualityNote;
    TArray<FIntPoint> SupportedResolutions;
    // Audio tab: one slider and percentage per bus, indexed by ELDAudioBus; PreviewBus is the bus last changed.
    UPROPERTY() TObjectPtr<USlider> BusSliders[int32(ELDAudioBus::Count)];
    UPROPERTY() TObjectPtr<UTextBlock> BusValues[int32(ELDAudioBus::Count)];
    ELDAudioBus PreviewBus=ELDAudioBus::Master;
    UPROPERTY() TObjectPtr<UTextBlock> ZoomValue;
    UPROPERTY() TObjectPtr<UTextBlock> FollowNote;
    // Built once in ULDControlSettings::Definitions() order, so a rebind keeps focus and every name stays stable.
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> BindingKeys;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> BindingNotes;
    TWeakObjectPtr<ULDGameInstance> SettingsInstance;
    FLDDisplaySettings DisplayDraft;
    // Display values the engine verifiably took: read while no apply had failed, or the last successful apply or retry.
    // The draft is compared with these, never with settings fields that a failed apply has already written.
    FLDDisplaySettings AppliedDisplay;
    bool bAppliedDisplayKnown = false;
    bool bDisplayAvailable = false;
    // The draft differs from the verified display values, or a failed apply is still unresolved; Apply, Revert and the
    // close prompt follow it.
    bool bDisplayDraftDirty = false;
    // The instance refused this exact draft; applying it again would only repeat the failure, so Apply waits for an edit.
    bool bDisplayDraftRejected = false;
    // The latest display result worth showing in the apply bar; empty while the bar describes the draft itself.
    FString DisplayMessage;
    bool bDisplayMessageProblem = false;
    // Mouse and controller captures are tracked apart: grabbing the handle with the mouse ends a controller capture first.
    bool bVolumeMouseCapture=false;
    // The last 5% mark a dragged slider ticked at.
    int32 VolumeTick=INDEX_NONE;
    UPROPERTY() TObjectPtr<UWidget> DialogFace;
    bool bVolumeControllerCapture=false;
    // USlider::SetValue broadcasts OnValueChanged; syncing the slider from the applied value must not apply it again.
    bool bSyncingVolume=false;
    // A volume change waits for the instance's debounced flush; its real result is shown once the flush has run.
    bool bVolumeSavePending=false;
    // The instance's debounced save (volume, zoom or follow) as last seen, so its end is noticed whoever requested it.
    bool bSeenFlushPending=false;
    // The storage actions the title bar currently offers; any change in the settings state that alters them refreshes it.
    bool bShownRetrySave=false;
    bool bShownRecover=false;
    ELDDisplaySettingsStatus SeenDisplayStatus = ELDDisplaySettingsStatus::Unavailable;
    void ShowCategory(ECategory Next);
    // True when Point (screen space) is over a shown category tab; a tab click during a key capture switches pages instead.
    bool IsCategoryTabAt(const FVector2D& Point) const;
    void Populate();
    void PopulatePreferences();
    void MarkChosen(FName Option,bool bChosen);
    void SetSwitch(FName Option,bool bOn);
    void PopulateBindings();
    // The effects tab steps the session-only hit-feel tunables (LDHitFeel); they never enter the settings file.
    void PopulateEffects();
    void StepEffect(int32 Field,int32 Direction);
    void PopulateDisplay();
    void PopulateFooter();
    void FooterActions(bool& bRetrySave, bool& bRecover) const;
    void SetFeedback(const FString& Message, bool bProblem);
    void ShowPageHint();
    void RefreshDisplayDraft();
    void EditDisplayDraft();
    // A failed apply wrote its request into the settings fields without the engine taking it; until an apply or a retry
    // confirms the live values again, the display page keeps an unapplied change.
    bool DisplayApplyUnresolved() const;
    // After a retry (here or elsewhere) confirms the live values, they become the verified values the draft is compared with.
    void AdoptVerifiedDisplay();
    void RebuildResolutionChoices();
    void StepResolution(int32 Direction);
    void StepQuality(int32 Direction);
    void SetDisplayMessage(const FLDDisplaySettingsResult& Result);
    void ChangePreference(TFunction<void(ULDControlSettings&)> Change);
    void ShowChild(EChildConfirmation Which);
    void AskReset();
    void ShowRecoveryConfirmation();
    void BeginCapture(FName Action);
    void EndCapture();
    // True when the draft was applied (saved, or only its save failed); a refusal is shown and disables Apply until an edit.
    bool ApplyDisplay(FString& Message);
    void ApplyDisplay();
    // A refusal keeps the close prompt open with the failure and focuses "discard and return".
    void ApplyDisplayAndReturn();
    void KeepDisplayTrial();
    void RevertDisplayTrial();
    void ToggleArtPerformance();
    // Restore defaults (VISION_AND_UI settings page) for the page that asked: a preference group applies and saves at once; the
    // display page makes the product defaults the draft and applies it through the normal display apply.
    void ConfirmResetDefaults();
    void RestoreDisplayDefaults(ULDGameInstance& Instance);
    FReply CaptureKey(FKey Key);
    void PreviewBusVolume();
    void ApplyBusVolume(ELDAudioBus Bus,float Value);
    void EndVolumeCapture(bool& bCaptured);
    UFUNCTION() void HandleMasterVolumeChanged(float Value);
    // The music itself is the preview: the slider changes the playing track's level, so no click sounds.
    UFUNCTION() void HandleMusicVolumeChanged(float Value);
    UFUNCTION() void HandleSfxVolumeChanged(float Value);
    UFUNCTION() void HandleUiVolumeChanged(float Value);
    UFUNCTION() void HandleAmbienceVolumeChanged(float Value);
    UFUNCTION() void HandleVolumeMouseCaptureBegin();
    UFUNCTION() void HandleVolumeMouseCaptureEnd();
    UFUNCTION() void HandleVolumeControllerCaptureBegin();
    UFUNCTION() void HandleVolumeControllerCaptureEnd();
};
