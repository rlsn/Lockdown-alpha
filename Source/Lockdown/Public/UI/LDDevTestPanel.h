#pragma once
#include "CoreMinimal.h"
#include "UI/LDWidgets.h"
#include "Components/ComboBoxString.h"
#include "Development/LDDevTestProtocol.h"
#include "LDDevTestPanel.generated.h"
class UBorder;
class UEditableTextBox;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;
struct FLDCombatOwnerView;
struct FLDDemoContentDefinitions;
struct FLDProgressionView;

// Pure formatting of the DEV test panel (#78): rows from the approved runtime catalog and the own projections only.
// Nothing here decides a result; every action is one DEV test command the authority admits or refuses.
namespace LDDevPanel
{
    // Level, XP and unspent points; an unprojected view reads as syncing, never as 0.
    LOCKDOWN_API FString StatusLine(const FLDProgressionView* Progression);
    // The stat's name in player terms with its entry unit.
    LOCKDOWN_API FString StatLabel(const LDDevTest::FStatField& Field);
    // The committed final value with its sources (the test layer included) from the owner projection only.
    LOCKDOWN_API FString AttributeLine(const FLDCombatOwnerView* Combat,uint8 Attribute);
    LOCKDOWN_API FString CooldownRemaining(int64 ReadyAtMs,bool bClock,int64 NowMs);
    LOCKDOWN_API bool CaptureDraft(const FLDResearchBuild& Sample,FLDResearchBuild& Draft,FString& Error);
    // The authority's answer in one line: admission refusal, applied, or refused with its reason.
    LOCKDOWN_API FString ResultLine(const FLDDevTestResult& Result);
    // P4-C 后街练功场 strip: the lit 连招 segment (0 无限连招, 1 L8, 2 L16; INDEX_NONE for a real check below L8) from the own
    // projections: unlimited skills, else the level reached.
    LOCKDOWN_API int32 BudgetSegment(bool bUnlimited,int32 Level);
    // The strip shows in the practice field only, and hides while the build page or the stat ring is up (the six frozen pages
    // keep every pixel) and while the drawer (Ctrl+Enter) is open.
    LOCKDOWN_API bool StripShown(bool bPractice,bool bBuildPageUp,bool bDrawerOpen);
    // The strip's top edge below the HUD's top-centre stack, in 1080p layout units.
    inline constexpr float StripTop=150.f;
}

// Use the combo's native Slate text for its selected value and popup rows.
UCLASS()
class ULDDevTestPicker : public UComboBoxString
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};

// The VFX field exposes practice controls to each player. Opted-in development rooms show the full developer panel.
// The server validates commands on the owning connection. Only the room host sees room-wide controls.
UCLASS()
class LOCKDOWN_API ULDDevTestPanel : public ULDPanel
{
    GENERATED_BODY()
public:
    // The controller's SubmitDevTest: the request id, or 0 with the local refusal reason.
    TFunction<uint64(ELDDevTestOp,int64,ELDGrowthReason&,FName,uint8,uint8)> Submit;
    // Called on every HUD refresh with the own projections (nullptr when not projected) and the approved catalog.
    void Present(const FLDProgressionView* Progression,const FLDCombatOwnerView* Combat,const FLDDemoContentDefinitions* Content,bool bHost);
    void HandleResult(const FLDDevTestResult& Result);
    // Sends one command and shows the local answer; the panel's buttons and automation both use it.
    bool Send(ELDDevTestOp Op,int64 Amount=0,FName Definition=NAME_None,uint8 SlotIndex=0,uint8 Stat=0);
    // Reads an amount or a stat value field and sends it; a malformed entry is refused locally and sends nothing.
    bool SendAmount(ELDDevTestOp Op,const FString& Text);
    bool SendStat(int32 FieldIndex,const FString& Text);
    void RepeatLast();
    void ShowPage(int32 Index);
    const FString& FeedbackText() const {return Feedback;}
    // P4-C: the pointer is over the shown practice strip (the HUD's IsUIAt keeps world clicks off it).
    bool IsStripHit(FVector2D Absolute) const;
    virtual bool IsPanelOpen() const override {return bOpen;}
    virtual void OpenPanel() override;
    virtual bool ClosePanel() override;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual UWidget* FocusScope() const override;
    virtual UWidget* HitArea() const override;
    virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
private:
    // P4-C 后街练功场: the always-on top strip of three toggles (the drawer below keeps the advanced practice controls).
    UPROPERTY() TObjectPtr<UWidget> PracticeStrip;
    UPROPERTY() TObjectPtr<UWidget> MainFrame;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> BudgetButtons;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> SparringButtons;
    UPROPERTY() TObjectPtr<ULDCommandButton> ResetButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> DuelButton;
    bool bStripShown=false;
    UWidget* BuildStrip();
    void PresentStrip(const FLDProgressionView* Progression,const FLDCombatOwnerView* Combat,bool bHost);
    void ApplyVisibility();
    UPROPERTY() TObjectPtr<UBorder> MainPanel;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UTextBlock> NoCooldownLabel;
    UPROPERTY() TObjectPtr<UTextBlock> FeedbackLine;
    UPROPERTY() TObjectPtr<UVerticalBox> VFXSection;
    UPROPERTY() TObjectPtr<UWidget> ResearchBody;
    UPROPERTY() TObjectPtr<UWidget> DummyHealthButton;
    UPROPERTY() TObjectPtr<UWidget> ReturnFromPracticeButton;
    UPROPERTY() TObjectPtr<UTextBlock> DummyHealthState;
    UPROPERTY() TObjectPtr<UComboBoxString> SkillPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> CardPicker;
    void BuildVFXCatalog(const FLDDemoContentDefinitions& Content);
    TArray<TPair<uint8,FName>> SkillOptions;
    TArray<FName> CardOptions;
    UPROPERTY() TObjectPtr<UEditableTextBox> XPBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> MomentumBox;
    // The hit-feel tunables (LDHitFeel::Fields): local client console variables, not DEV test commands.
    UPROPERTY() TObjectPtr<UComboBoxString> FeelPicker;
    UPROPERTY() TObjectPtr<UTextBlock> FeelValue;
    UPROPERTY() TObjectPtr<UComboBoxString> PracticeFeelPicker;
    UPROPERTY() TObjectPtr<UTextBlock> PracticeFeelValue;
    void PresentFeel();
    bool bCatalogBuilt=false;
    FString Feedback;
    bool bOpen=false;
    void BuildCatalog(const FLDDemoContentDefinitions& Content);
    void ShowFeedback(const FString& Text);
    UPROPERTY() TObjectPtr<UWidgetSwitcher> Pages;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> Tabs;
    UPROPERTY() TObjectPtr<UTextBlock> PageTitle;
    UPROPERTY() TObjectPtr<UTextBlock> CombatDetails;
    UPROPERTY() TObjectPtr<UTextBlock> PacingDetails;
    UPROPERTY() TObjectPtr<UTextBlock> TelemetryDetails;
    UPROPERTY() TObjectPtr<UTextBlock> ComparisonDetails;
    UPROPERTY() TObjectPtr<UTextBlock> DraftDetails;
    UPROPERTY() TObjectPtr<UTextBlock> BookmarkDetails;
    UPROPERTY() TObjectPtr<UTextBlock> CardPageLabel;
    UPROPERTY() TObjectPtr<UTextBlock> SourcePageLabel;
    UPROPERTY() TObjectPtr<UTextBlock> SourceDetails;
    UPROPERTY() TObjectPtr<UEditableTextBox> LevelBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> ExtraPointsBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> CardSearch;
    UPROPERTY() TArray<TObjectPtr<UEditableTextBox>> AllocationBoxes;
    UPROPERTY() TArray<TObjectPtr<UComboBoxString>> DeliveryPickers;
    UPROPERTY() TArray<TObjectPtr<UComboBoxString>> NonAttackPickers;
    UPROPERTY() TObjectPtr<UComboBoxString> SlotCountPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> TargetPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> ElementPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> CardSkillPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> PresetPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> AIPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> SitePicker;
    UPROPERTY() TObjectPtr<UComboBoxString> AttributePicker;
    UPROPERTY() TObjectPtr<UEditableTextBox> AttributeValue;
    UPROPERTY() TObjectPtr<UTextBlock> AttributeDetails;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> DraftCardLabels;
    UPROPERTY() TArray<TObjectPtr<UWidget>> DraftCardRows;
    UPROPERTY() TArray<TObjectPtr<UWidget>> HostControls;
    UPROPERTY() TArray<TObjectPtr<UWidget>> FullControls;
    TArray<TArray<FName>> DeliveryIds;
    TArray<FGuid> AIIds;
    FString RosterKey;
    TArray<FVector> Sites;
    TArray<FName> FilteredCards;
    FLDResearchBuild Draft;
    FLDResearchSample LatestSample;
    FLDResearchSample Baseline;
    FLDResearchSample TrialA, TrialB;
    FVector Bookmark=FVector::ZeroVector;
    bool bHasBookmark=false, bReading=false, bCaptureDraft=false;
    bool bSampleBaseline=false;
    int32 CaptureTrial=0, CardPage=0, SourcePage=0;
    uint64 SampleRequest=0;
    uint32 SampleGeneration=0;
    bool bSampleSubmitted=false;
    uint32 ShownMatch=0;
    double NextSampleAt=0;
    const FLDDemoContentDefinitions* Catalog=nullptr;
    TFunction<void()> LastAction;
    void RefreshDraft();
    bool ReadDraft();
    void FilterCards();
    void AddDraftCard();
    void ApplyDraft(bool bAI);
    void Sample(bool bCapture=false,int32 Purpose=0);
    void PresentTelemetry();
    void Preset(bool bSave);
    void Teleport(const FVector& Position);
    bool ResearchCommand(ELDDevTestOp Op,int64 Amount=0,FGuid Target=FGuid(),const FLDResearchBuild& Recipe=FLDResearchBuild());
    FGuid SelectedAI() const;
    void RefreshSources();
    void ExportTelemetry();
};
