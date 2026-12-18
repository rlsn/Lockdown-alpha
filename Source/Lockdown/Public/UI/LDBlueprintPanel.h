#pragma once
#include "CoreMinimal.h"
#include "UI/LDWidgets.h"
#include "Development/LDBuildBlueprint.h"
#include "UI/LDBuildPin.h"
#include "LDBlueprintPanel.generated.h"
class UBorder;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class FLDDemoContentSnapshot;
class ULDBuildBlueprintComponent;

// #198 §10 构筑蓝图 page (the popup kit's full page, menus redesign 2026-12-12): on the left this match (the owner's read-only
// record of the last match, ULDBuildBlueprintComponent) and the saved files of Saved/Blueprints; on the right the chosen one's
// build, a strictly validated read-only view; explicit export / open-folder actions in the foot. It formats the
// record only: it never writes runtime state, grants an ability or restores a forgotten active, and a fact that was
// not collected shows as 未采集, never as 0.
UCLASS()
class LOCKDOWN_API ULDBlueprintPanel : public ULDPanel
{
    GENERATED_BODY()
public:
    virtual bool IsPanelOpen() const override { return bOpen; }
    virtual void OpenPanel() override;
    virtual bool ClosePanel() override;
    // Player-facing text of one valid record (also used for an imported file).
    static FString Describe(const FLDBlueprintRecord& Record, const FLDDemoContentDefinitions* Definitions);
    // B5: the shown pin's cards in five lanes (Q, W, E, the dash, the body), each lane in the pin's order; the visual strip
    // draws one lane per slot, its cards linked by a bolt.
    static TArray<TArray<FName>> PinLanes(const FLDBuildPin& Pin);
    // B5: the 路标 stamp's scale Age seconds after pinning: it drops from StampFrom to 1 within StampLand (an Arrive), stays,
    // and is gone (0) after StampStay.
    static constexpr float StampFrom=1.7f;
    static constexpr double StampLand=.22;
    static constexpr double StampStay=1.6;
    static float PinStampScale(double Age);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
    virtual UWidget* FocusScope() const override;
    virtual UWidget* HitArea() const override;
private:
    // Match: this match's record is the one shown; List: none is chosen; Imported: a saved file is shown; Template: one of the
    // five built-in street templates (P4-C Build Pin C1).
    enum class EMode : uint8 { Match, List, Imported, Template };
    // P4-C Build Pin C1: the street template Index on the right, read-only.
    void ShowTemplate(int32 Index);
    // The pin the right side offers (a template's, this match's or a saved file's build; empty: none) and the current pin's line.
    FLDBuildPin ShownPin;
    int32 SelectedTemplate=INDEX_NONE;
    void RefreshPin();
    // 钉为下局路标 (or, when the shown build is already the pin, 取消下局路标): written to the local settings only.
    void PinShown();
    // B5: paints the visual strip (lanes, bolts, the name stamp and the 路标 seal).
    void PaintStrip(const LDUIPaint::FContext& P);
    UPROPERTY() TObjectPtr<UVerticalBox> TemplateList;
    UPROPERTY() TObjectPtr<UTextBlock> PinText;
    UPROPERTY() TObjectPtr<ULDCommandButton> PinButton;
    // B5: the visual strip over the shown build and when the shown build was last pinned (-1: no stamp).
    UPROPERTY() TObjectPtr<UWidget> PinStrip;
    double PinnedAt=-1.;
    void ShowMatch();
    // Reads the saved files again into the left column.
    void ShowList();
    // The chosen match's build on the right, or the prompt to choose one.
    void ShowDetail(bool bShown);
    void ShowImported(const FString& Path);
    void RefreshMatch();
    void SetAction(const FString& Text);
    void ShowRecord(const FLDBlueprintRecord& Record,const FLDDemoContentDefinitions* Local);
    FLDBlueprintRecord DisplayRecord;
    void ShowVersion(int32 Index,const FLDDemoContentDefinitions* Local);
    ULDBuildBlueprintComponent* Channel() const;
    const FLDDemoContentDefinitions* Definitions();
    UPROPERTY() TObjectPtr<UWidget> MainPanel;
    UPROPERTY() TObjectPtr<UWidget> DialogFace;
    UPROPERTY() TObjectPtr<UWidget> MatchSection;
    UPROPERTY() TObjectPtr<UVerticalBox> MatchTile;
    UPROPERTY() TObjectPtr<UWidget> PastSection;
    UPROPERTY() TObjectPtr<UScrollBox> FileScroll;
    UPROPERTY() TObjectPtr<UWidget> Placeholder;
    UPROPERTY() TObjectPtr<UWidget> DetailColumn;
    // The saved file shown on the right (Imported).
    FString SelectedPath;
    UPROPERTY() TObjectPtr<UTextBlock> SourceText;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UTextBlock> NoticeText;
    UPROPERTY() TObjectPtr<UTextBlock> BodyText;
    UPROPERTY() TObjectPtr<UVerticalBox> FileList;
    UPROPERTY() TObjectPtr<UVerticalBox> StructureList;
    UPROPERTY() TObjectPtr<UTextBlock> PreviewText;
    UPROPERTY() TObjectPtr<ULDCommandButton> HistoryButton;
    struct FTilePreview
    {
        TObjectPtr<ULDCommandButton> Button;
        FString Detail;
    };
    TArray<FTilePreview> TilePreviews;
    FString PinnedDetail;
    bool bHistory=false;
    UPROPERTY() TObjectPtr<UScrollBox> Scroll;
    UPROPERTY() TObjectPtr<ULDCommandButton> ExportButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> ImportButton;
    UPROPERTY() TObjectPtr<UTextBlock> ActionText;
    EMode Mode = EMode::Match;
    bool bOpen = false;
    // Opened from the main menu: no match record exists, so the page is only the saved-file list and its read-only views.
    bool bListOnly = false;
    // What the match view last showed, so a tick without a change rewrites nothing.
    uint8 ShownState = MAX_uint8;
    FGuid ShownResult;
    bool bShownSaved = false;
    FString ShownProblem;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    bool bContentTried = false;
    FString LocalProduct;
};
