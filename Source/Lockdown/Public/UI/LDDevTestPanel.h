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
    // The authority's answer in one line: admission refusal, applied, or refused with its reason.
    LOCKDOWN_API FString ResultLine(const FLDDevTestResult& Result);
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
    // The first daily modifier picked for SetDailyPreset (0: none yet).
    int32 DailyPick=0;
    // Reads an amount or a stat value field and sends it; a malformed entry is refused locally and sends nothing.
    bool SendAmount(ELDDevTestOp Op,const FString& Text);
    bool SendStat(int32 FieldIndex,const FString& Text);
    const FString& FeedbackText() const {return Feedback;}
    virtual bool IsPanelOpen() const override {return bOpen;}
    virtual void OpenPanel() override;
    virtual bool ClosePanel() override;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual UWidget* FocusScope() const override;
    virtual UWidget* HitArea() const override;
private:
    UPROPERTY() TObjectPtr<UBorder> MainPanel;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UTextBlock> NoCooldownLabel;
    UPROPERTY() TObjectPtr<UTextBlock> FeedbackLine;
    UPROPERTY() TObjectPtr<UVerticalBox> VFXSection;
    UPROPERTY() TObjectPtr<UVerticalBox> DeveloperSection;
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
    UPROPERTY() TArray<TObjectPtr<UEditableTextBox>> StatBoxes;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> StatLines;
    // The hit-feel tunables (LDHitFeel::Fields): local client console variables, not DEV test commands.
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> FeelValues;
    void PresentFeel();
    UPROPERTY() TObjectPtr<UVerticalBox> PointList;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PointNames;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PointHeld;
    UPROPERTY() TObjectPtr<UWidget> HostSection;
    TArray<FName> ShownStats;
    int64 ShownUnspent=0;
    bool bCatalogBuilt=false;
    FString Feedback;
    bool bOpen=false;
    void BuildCatalog(const FLDDemoContentDefinitions& Content);
    void ShowFeedback(const FString& Text);
};
