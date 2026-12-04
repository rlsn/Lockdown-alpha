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
class UWrapBox;
struct FLDCombatOwnerView;
struct FLDDemoContentDefinitions;
struct FLDProgressionView;

// Pure formatting and filtering of the DEV test menu (#78): rows from the approved runtime catalog and the own projections
// only. Nothing here decides a result; every gameplay action is one DEV test command the authority admits or refuses.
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

    // Where a menu row works. The server admits only practice commands on the VFX test field and the full set in an
    // opted-in development room, so the menu shows exactly the rows the room can execute.
    enum class EScope : uint8
    {
        Practice,  // both rooms
        Developer, // development room only
        Field,     // VFX test field only
        Local,     // this client only; sends no command
    };
    LOCKDOWN_API bool Shows(EScope Scope,bool bHostOnly,bool bTestField,bool bHost);
    // Every whitespace-separated term of Query occurs in Text, ignoring case. An empty query matches nothing.
    LOCKDOWN_API bool Matches(const FString& Query,const FString& Text);
    // The XP a grant needs to reach Level from CumulativeXP (false: unknown level or not above the current one).
    LOCKDOWN_API bool LevelXPNeeded(TConstArrayView<int64> Thresholds,int64 CumulativeXP,int32 Level,int64& OutXP);

    // An own build saved locally to replay later: XP, the signed points beyond what that XP earns (awards less shop spending),
    // the skill and attack mode in each slot, installed cards with their place (0..2 skill slot, 3 dash, 4 body), element
    // and picked skill (0 none, 1..3 Q/W/E), the library and the allocated stat points.
    struct FSavedBuild
    {
        struct FSkill { uint8 Slot=0; FName Id; bool bNonAttack=false; };
        struct FCard { FName Id; uint8 Place=0; uint8 Element=0; uint8 Pick=0; };
        int64 XP=0;
        int64 ExtraPoints=0;
        TArray<FSkill> Skills;
        TArray<FCard> Installed;
        TArray<FName> Library;
        TArray<TPair<FName,int32>> Stats;
    };
    // EarnedPoints: what the view's level and XP earn (LDProgression::EarnedPoints).
    LOCKDOWN_API FSavedBuild CaptureBuild(const FLDProgressionView& View,int64 EarnedPoints);
    LOCKDOWN_API FString EncodeBuild(const FSavedBuild& Build);
    // False on any malformed field; Out is then unspecified.
    LOCKDOWN_API bool DecodeBuild(const FString& Text,FSavedBuild& Out);
}

// Use the combo's native Slate text for its selected value and popup rows.
UCLASS()
class ULDDevTestPicker : public UComboBoxString
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};

// The test menu docked on the right (Ctrl+Enter): search, the live test switches, favourites, one tab per area and the
// last result with repeat. One menu serves the VFX test field and development rooms; LDDevPanel::Shows hides what the
// room cannot run. The server validates commands on the owning connection. Only the room host sees room-wide controls.
UCLASS()
class LOCKDOWN_API ULDDevTestPanel : public ULDPanel
{
    GENERATED_BODY()
public:
    // The controller's SubmitDevTest: the request id, or 0 with the local refusal reason.
    TFunction<uint64(ELDDevTestOp,int64,ELDGrowthReason&,FName,uint8,uint8)> Submit;
    // Called on every HUD refresh with the own projections (nullptr when not projected) and the approved catalog.
    void Present(const FLDProgressionView* Progression,const FLDCombatOwnerView* Combat,const FLDDemoContentDefinitions* Content,bool bInHost);
    void HandleResult(const FLDDevTestResult& Result);
    // Sends one command and shows the local answer; the menu's buttons and automation both use it.
    bool Send(ELDDevTestOp Op,int64 Amount=0,FName Definition=NAME_None,uint8 SlotIndex=0,uint8 Stat=0);
    // The first daily modifier picked for SetDailyPreset (0: none yet).
    int32 DailyPick=0;
    // Reads an amount or a stat value field and sends it; a malformed entry is refused locally and sends nothing.
    bool SendAmount(ELDDevTestOp Op,const FString& Text);
    bool SendStat(int32 FieldIndex,const FString& Text);
    // Runs the last action again with the values its fields hold now (Ctrl+R).
    void RepeatLast();
    const FString& FeedbackText() const {return Feedback;}
    virtual bool IsPanelOpen() const override {return bOpen;}
    virtual void OpenPanel() override;
    virtual bool ClosePanel() override;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual UWidget* FocusScope() const override;
    virtual UWidget* HitArea() const override;
private:
    enum class ETab : uint8 { Self, Build, World, Match, Local, Feel, Count };
    struct FRow
    {
        TWeakObjectPtr<UWidget> Widget;
        ETab Tab=ETab::Self;
        LDDevPanel::EScope Scope=LDDevPanel::EScope::Practice;
        bool bHostOnly=false;
        bool bHeading=false;
        FString Search;
        // Unset: always usable. Otherwise the row shows only while the room's stage or the own life allows it.
        TFunction<bool()> Available;
    };
    struct FAction
    {
        FString Label;
        TFunction<void()> Run;
        LDDevPanel::EScope Scope=LDDevPanel::EScope::Practice;
        bool bHostOnly=false;
        // Its row's Available: favourites and repeat check it like the row does.
        TFunction<bool()> Available;
    };
    struct FChip
    {
        TWeakObjectPtr<ULDCommandButton> Button;
        LDDevPanel::EScope Scope=LDDevPanel::EScope::Practice;
        bool bHostOnly=false;
    };

    UPROPERTY() TObjectPtr<UBorder> MainPanel;
    UPROPERTY() TObjectPtr<UTextBlock> RoomText;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UTextBlock> FeedbackLine;
    UPROPERTY() TObjectPtr<ULDCommandButton> RepeatButton;
    UPROPERTY() TObjectPtr<UEditableTextBox> SearchBox;
    UPROPERTY() TObjectPtr<UWrapBox> ChipBox;
    UPROPERTY() TObjectPtr<UWrapBox> FavoriteBox;
    UPROPERTY() TObjectPtr<UVerticalBox> RowList;
    UPROPERTY() TObjectPtr<UVerticalBox> CardResults;
    UPROPERTY() TObjectPtr<UTextBlock> EmptySearch;
    UPROPERTY() TObjectPtr<UTextBlock> DailyPickText;
    UPROPERTY() TObjectPtr<UTextBlock> CardCountText;
    UPROPERTY() TObjectPtr<UTextBlock> NetEmulationText;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> TabButtons;
    UPROPERTY() TObjectPtr<UComboBoxString> SkillPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> CardPicker;
    UPROPERTY() TObjectPtr<UComboBoxString> ElementPicker;
    UPROPERTY() TObjectPtr<UEditableTextBox> LevelBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> HealthBox;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> SavedBuildTexts;
    UPROPERTY() TObjectPtr<UEditableTextBox> XPBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> MomentumBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> PointsBox;
    UPROPERTY() TArray<TObjectPtr<UEditableTextBox>> StatBoxes;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> StatLines;
    // The hit-feel tunables (LDHitFeel::Fields): local client console variables, not DEV test commands.
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> FeelValues;
    UPROPERTY() TObjectPtr<UVerticalBox> PointList;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PointNames;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PointHeld;
    UFUNCTION() void HandleSearch(const FText& Text);

    TArray<FRow> Rows;
    TArray<FChip> Chips;
    TMap<FName,FAction> Actions;
    TArray<FName> Favorites;
    TArray<TPair<uint8,FName>> SkillOptions;
    TArray<FName> CardOptions;
    TArray<FString> CardSearch;
    TArray<FName> ShownStats;
    TArray<int64> XPThresholds;
    int32 ActiveSlots=0;
    // The own projection last presented (bValid false until projected); save reads it.
    FLDProgressionView ShownView;
    // A saved build replays as one command at a time; each applied result lets Present send the next. A refused install
    // goes to the back (another card may first have to provide its term) until a whole pass makes no progress.
    struct FLoadStep { TFunction<bool()> Run; bool bRetry=false; };
    TArray<FLoadStep> LoadSteps;
    FLoadStep LoadCurrent;
    const FLDDemoContentDefinitions* ShownContent=nullptr;
    int32 LoadSent=0;
    int32 LoadDeferred=0;
    // The replay answers only to its own request and stops when the match or the life it started in changes.
    uint64 LoadRequest=0;
    uint32 LoadGeneration=0;
    uint32 LoadLife=0;
    uint64 LastRequest=0;
    // A Listen Host can answer inside Submit, before the step knows its request id: those answers wait here.
    TArray<FLDDevTestResult> LoadEarly;
    bool bLoadSending=false;
    bool bLoadStepDue=false;
    uint64 AvailableMask=0;
    FString LastLabel;
    TFunction<void()> LastRun;
    FString Query;
    FString Feedback;
    ETab Tab=ETab::Self;
    int64 ShownUnspent=0;
    int32 CardCount=1;
    int32 NetPreset=0;
    bool bCatalogBuilt=false;
    bool bTestField=false;
    bool bHost=false;
    bool bScopeKnown=false;
    bool bOpen=false;

    void BuildCatalog(const FLDDemoContentDefinitions& Content);
    void PresentFeel();
    void ShowFeedback(const FString& Text,const FLinearColor& Color);
    void ShowFeedback(const FString& Text);
    // Runs a named action and remembers it for repeat; Ctrl+click toggles the action's favourite instead.
    void RunAction(FName Id);
    void Remember(const FString& Label,TFunction<void()> Run);
    void ToggleFavorite(FName Id);
    void RebuildFavorites();
    void RebuildCardResults();
    void SelectTab(ETab Next);
    void ApplyVisibility();
    void SetNetEmulation(int32 Preset);
    uint64 ComputeAvailable() const;
    void SetLevel(const FString& Text);
    void SaveBuild(int32 Index);
    void LoadBuild(int32 Index);
    void StopLoad(const FString& Why);
    void RefreshSavedBuilds();
};
