#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Types/SlateEnums.h"
#include "UI/LDTerms.h"
#include "UI/LDUIFonts.h"
#include "LDUIRoot.generated.h"

class UBorder;
class UCanvasPanel;
class UEditableTextBox;
class UHorizontalBox;
class USizeBox;
class UTextBlock;
class UVerticalBox;
class ULDCommandButton;
class ULDPanel;
class ULDWorldLabels;
class ULDWorldFeedback;
class ALDPlayerController;
class ALDGameState;
class FLDDemoContentSnapshot;
struct FLDDemoContentDefinitions;
struct FLDPublicMatchView;

// Local navigation only (VISION_AND_UI navigation; MOVEMENT_INPUT_AND_CAMERA input ownership): one main panel at a time, each with at most one child confirmation.
UENUM()
enum class ELDUIMainPanel : uint8 { None, Menu, Settings, Choices, DevTest };
enum class ELDUIInputLayer : uint8 { None, TextEditing, ChildConfirmation, MainPanel };
enum class ELDFrontendAttempt : uint8 { None, Host, Join };
// Notice: a frontend message with one 知道了 button (why the room ended or the connection dropped).
enum class ELDRootConfirm : uint8 { None, Exit, LeaveRoom, Notice };

// The lobby's answer line (UI-04): an answer shows for InfoSeconds, a refusal for RefusalSeconds; a room command still
// waiting for its receipt keeps its line.
namespace LDLobbyLine
{
    inline constexpr double InfoSeconds = 4.;
    inline constexpr double RefusalSeconds = 9.;
    inline bool Visible(double Age, bool bRefused, bool bPending)
    {
        return bPending || (Age >= 0. && Age < (bRefused ? RefusalSeconds : InfoSeconds));
    }
    // A new line is a refusal only when it came with a new serial the controller marked refused; text replaced under the
    // same serial (the pending "处理中" line) never is.
    inline bool Refused(uint32 SeenSerial, uint32 Serial, uint32 RefusedSerial)
    {
        return Serial != SeenSerial && Serial != 0 && RefusedSerial == Serial;
    }
}

// UE reloads the frontend map after a failed join or host, so the typed endpoint, the open page and the attempt
// outcome must outlive the root widget. Held by the GameInstance for this process only; never written to disk.
UCLASS()
class ULDStartPageDraft : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    FString Address, Port, Endpoint, Notice, SeenConnection;
    ELDFrontendAttempt Attempt = ELDFrontendAttempt::None;
    // The attempt Notice reports, so the start page shows it on that card; None shows it under the page.
    ELDFrontendAttempt NoticeFor = ELDFrontendAttempt::None;
    bool bStartPage = false;
};

UCLASS()
class LOCKDOWN_API ULDUIRoot : public UUserWidget
{
    GENERATED_BODY()
public:
    // Highest active local layer. Back consumes exactly one layer per press:
    // CloseTopModal -> cancel Armed -> CloseTopPanel -> ToggleMainPanel(Menu).
    ELDUIInputLayer TopInputLayer() const;
    // Ends text editing, else closes the topmost child confirmation (the root's own, else the open main panel's).
    // True when that layer consumed Back, including a panel prompt that must be answered explicitly.
    bool CloseTopModal();
    // The open main panel's child confirmation when it waits without capturing input (ULDPanel::ChildConfirmationYields) and
    // nothing above it (text editing, the root's own confirmation) holds input; null otherwise.
    ULDPanel* YieldingConfirmation() const;
    // Closes the open main panel; the frontend Start page first cancels its in-flight join.
    // True also when the panel kept itself open by showing its own confirmation.
    bool CloseTopPanel();
    ELDUIMainPanel ActiveMainPanel() const;
    // One main panel at a time: closes the others first and toggles the active one closed.
    void ToggleMainPanel(ELDUIMainPanel Panel);
    // Opens a registered panel without toggling (such as the growth panel's automatic open for a new offer or new points).
    // False when it is not registered, the root confirmation is up, or another panel keeps itself open.
    bool ShowMainPanel(ELDUIMainPanel Panel);
    // HUD-created Attributes/Choices/DevTest panels, held weakly; nullptr unregisters.
    void RegisterMainPanel(ELDUIMainPanel Panel, ULDPanel* Widget);
    // The single leave path (lobby, in-match menu and the HUD result screen): back to the frontend.
    void LeaveRoom();
    void ToggleMenu();
    bool PointerOverUI() const;
    void DismissMenu();
    bool IsMenuOpen() const {return bMenuOpen;}
    // The match's results phase: the HUD result screen owns the page and Back opens no menu over it (like the lobby).
    bool IsResultsPage() const {return bInResults;}
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry, float Delta) override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
private:
    // Overhead unit names: the bottom layer of the world canvas, shown exactly while the in-match HUD is.
    UPROPERTY() TObjectPtr<ULDWorldLabels> WorldLabels;
    // Floating numbers, own rewards and level-up/kill confirmations over the bodies; above the names, shown like them.
    UPROPERTY() TObjectPtr<ULDWorldFeedback> WorldFeedback;
    UPROPERTY() TObjectPtr<USizeBox> FrontendPage;
    UPROPERTY() TObjectPtr<UVerticalBox> MainMenu;
    UPROPERTY() TObjectPtr<UVerticalBox> StartPage;
    // The title screen keeps the picture's people clear: the logo in the sky, the buttons on the ground, the version and the
    // slang note in the bottom corners; the page panel only frames the start page.
    UPROPERTY() TObjectPtr<UWidget> FrontendLogo;
    // Main menu rows (poster column, approved candidate A): each row's button, caption and grey state on its right; the
    // hovered or focused plain row turns into the white block, so the tick recolours its words.
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> MenuRowButtons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> MenuRowCaptions;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> MenuRowStates;
    UPROPERTY() TObjectPtr<UTextBlock> CodexState;
    UPROPERTY() TObjectPtr<UTextBlock> BlueprintState;
    // The nickname corner (bottom left) and its name.
    UPROPERTY() TObjectPtr<UWidget> NameCorner;
    UPROPERTY() TObjectPtr<UTextBlock> NameCornerText;
    // A failure notice reads as one plain sentence; the engine's codes wait behind 详情.
    UPROPERTY() TObjectPtr<ULDCommandButton> NoticeDetailButton;
    UPROPERTY() TObjectPtr<UTextBlock> NoticeDetail;
    bool bNoticeDetailOpen = false;
    UPROPERTY() TArray<TObjectPtr<UWidget>> FrontendCorners;
    UPROPERTY() TObjectPtr<UWidget> FrontendBackground;
    UPROPERTY() TObjectPtr<class UBorder> FrontendPanel;
    // The title's low fog layer and the logo's neon glow copies, animated in TickFrontend (interface motion only).
    UPROPERTY() TObjectPtr<UWidget> FrontendFog;
    UPROPERTY() TArray<TObjectPtr<UWidget>> FrontendNeon;
    double FrontendShownAt=-1.;
    UPROPERTY() TObjectPtr<UEditableTextBox> NameBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> AddressBox;
    UPROPERTY() TObjectPtr<UEditableTextBox> PortBox;
    UPROPERTY() TObjectPtr<ULDCommandButton> StartButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> HostButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> JoinButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> CancelJoinButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> StartBackButton;
    UPROPERTY() TObjectPtr<UTextBlock> Feedback;
    // The start page's two cards: each shows its own attempt's notice and, while that attempt runs, a turning ring.
    UPROPERTY() TObjectPtr<UTextBlock> HostFeedback;
    UPROPERTY() TObjectPtr<UTextBlock> JoinFeedback;
    UPROPERTY() TObjectPtr<UWidget> HostRing;
    UPROPERTY() TObjectPtr<UWidget> JoinRing;
    UPROPERTY() TObjectPtr<UTextBlock> SettingsStatus;
    UPROPERTY() TObjectPtr<USizeBox> LobbyPage;
    // Full-screen picture behind the lobby page (LDUIBackgrounds), shown exactly while the lobby is; null when missing.
    UPROPERTY() TObjectPtr<UWidget> LobbyBackground;
    // Lobby (approved candidate C, the group photo): the stage the figures and their plates stand on, the room line beside
    // the title, the rule lines read from the content, the ready count, its label and what still blocks the start; per seat
    // the stamp of who sits there and whether they are ready, and when it last changed (the plate's 200 ms wipe).
    UPROPERTY() TObjectPtr<UTextBlock> LobbyRoomLine;
    UPROPERTY() TObjectPtr<UVerticalBox> LobbyRules;
    bool bLobbyRulesBuilt = false;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyMeterFigure;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyMeterLabel;
    UPROPERTY() TObjectPtr<UWidget> AIRow;
    UPROPERTY() TObjectPtr<UWidget> PracticeRow;
    UPROPERTY() TObjectPtr<UTextBlock> PracticeState;
    uint32 SeatCardKeys[8]={};
    double SeatCardAt[8]={};
    UPROPERTY() TObjectPtr<UHorizontalBox> RoomAddressRow;
    UPROPERTY() TObjectPtr<UTextBlock> RoomAddressLabel;
    UPROPERTY() TObjectPtr<ULDCommandButton> CopyAddressButton;
    UPROPERTY() TObjectPtr<UCanvasPanel> LobbyStage;
    UPROPERTY() TObjectPtr<ULDCommandButton> AIFewerButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> AIMoreButton;
    UPROPERTY() TObjectPtr<UTextBlock> AIFigure;
    UPROPERTY() TObjectPtr<ULDCommandButton> ReadyButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> StartMatchButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> PracticeSwitch;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyBlocker;
    UPROPERTY() TObjectPtr<UTextBlock> LobbyFeedback;
    UPROPERTY() TObjectPtr<USizeBox> MenuPage;
    // Spec §6.5 连锁图鉴: the main menu's page of the local codex (a menu page, so its list may scroll).
    UPROPERTY() TObjectPtr<USizeBox> CodexPage;
    UPROPERTY() TObjectPtr<UTextBlock> CodexCount;
    UPROPERTY() TObjectPtr<UVerticalBox> CodexRows;
    UPROPERTY() TObjectPtr<ULDCommandButton> CodexBack;
    bool bCodexOpen = false;
    // 怎么玩: the main menu's page of six short cards (one title and one line each), paged with 上一张/下一张. It opens by
    // itself the first time this computer shows the main menu (a local flag) and from its button afterwards.
    UPROPERTY() TObjectPtr<USizeBox> HowToPage;
    UPROPERTY() TObjectPtr<UTextBlock> HowToTitle;
    UPROPERTY() TObjectPtr<UTextBlock> HowToBody;
    UPROPERTY() TObjectPtr<UTextBlock> HowToCount;
    UPROPERTY() TObjectPtr<ULDCommandButton> HowToBack;
    bool bHowToOpen = false;
    int32 HowToIndex = 0;
    UPROPERTY() TObjectPtr<UTextBlock> MenuPause;
    UPROPERTY() TObjectPtr<UTextBlock> MenuFeedback;
    // UI-01 (mock B3): the light shade over the world while the in-match menu card is open; the HUD draws above it.
    UPROPERTY() TObjectPtr<UWidget> MenuDim;
    // The in-match menu's rule reference (LDHUD::RulesPage): the card's lower part, its tabs and its lines.
    UPROPERTY() TObjectPtr<USizeBox> RulesPanel;
    UPROPERTY() TObjectPtr<UVerticalBox> RulesRows;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> RulesTabCaptions;
    int32 RulesTab = 0;
    void ToggleRules();
    void ShowRulesTab(int32 Tab);
    // 进场片花 (APP_SPEC 7): the screen over a room-to-match start, a results-to-room return and the arrival in a room world.
    // It names the map, the head count and the format, every seat with its real state (connected, loading, ready) and one
    // rotating 怎么玩 line in the current keys; a stopped room says why in one sentence.
    UPROPERTY() TObjectPtr<UWidget> Bumper;
    UPROPERTY() TObjectPtr<UTextBlock> BumperHeadline;
    UPROPERTY() TObjectPtr<UTextBlock> BumperFormat;
    UPROPERTY() TObjectPtr<UHorizontalBox> BumperSeats;
    UPROPERTY() TObjectPtr<UTextBlock> BumperHowTo;
    UPROPERTY() TObjectPtr<UTextBlock> BumperProblem;
    uint32 BumperSeatsKey = 0;
    double BumperShownAt = -1.;
    double BumperReleasedAt = -1.;
    // The match phase the bumper saw last tick (MAX_uint8 before any), so a start that skips Starting still raises it.
    uint8 BumperSeenPhase = MAX_uint8;
    UPROPERTY() TObjectPtr<UBorder> ConfirmLayer;
    UPROPERTY() TObjectPtr<UTextBlock> ConfirmText;
    // Indexed by ELDRootConfirm: the button row of each confirmation and its safe (cancel) focus target.
    UPROPERTY() TArray<TObjectPtr<UWidget>> ConfirmRows;
    UPROPERTY() TArray<TObjectPtr<UWidget>> ConfirmCancels;
    // The Notice confirmation's sentence.
    FString ConfirmNotice;
    UPROPERTY() TArray<TObjectPtr<USizeBox>> Pages;
    TWeakObjectPtr<ULDPanel> MainPanels[2];
    ELDRootConfirm Confirm = ELDRootConfirm::None;
    ELDFrontendAttempt AppliedAttempt = ELDFrontendAttempt::None;
    bool bMenuOpen = false;
    bool bInLobby = false;
    bool bInResults = false;
    bool bStartPage = false;
    bool bFrontendHidden = false;
    bool bSettingsWasOpen = false;
    bool bListenPortValid = false;
    bool bRosterBuilt = false;
    bool bSeenHost = false;
    uint32 SeenLobbyGeneration = 0;
    // The lobby the join, leave and ready sounds last compared with (RefreshLobby).
    uint32 SoundLobbyGeneration = 0;
    TArray<FGuid> SoundLobbyMembers;
    bool bSoundLobbyOwner = false;
    bool bSoundLobbyReady = false;
    uint64 SeenLobbyRoster = 0;
    uint64 SeenLobbyPublic = 0;
    FGuid SeenSelf;
    FGuid SeenLobbyResult;
    uint64 SeenLobbyResultSerial = 0;
    TSharedPtr<const FLDDemoContentSnapshot> ResultContent;
    bool bResultContentTried = false;
    float AppliedTextScale = 1;
    float AppliedPageHeight = 0;
    UFUNCTION() void Ready();
    UFUNCTION() void StartMatch();
    UFUNCTION() void Host();
    UFUNCTION() void Join();
    UFUNCTION() void Resume();
    UFUNCTION() void Leave();
    UFUNCTION() void Exit();
    UFUNCTION() void TextCommitted(const FText& Text, ETextCommit::Type Method);
    UFUNCTION() void AddressTextChanged(const FText& Text);
    UFUNCTION() void AddressTextCommitted(const FText& Text, ETextCommit::Type Method);
    void CopyRoomAddress();
    FString ResolveRoomEndpoint() const;
    bool bSplittingAddress = false;
    FString LastAddressInput;
    FString CachedRoomEndpoint;
    uint32 CachedRoomGeneration = 0;
    int32 CachedRoomPort = -1;
    // The lobby's answer line: the last room command's answer or the copied address, since when, and whether it is a
    // refusal (orange, held longer); SeenLobbyIntent/Serial are the controller's last IntentFeedback it took.
    FString LobbyLine;
    double LobbyLineAt = -1.;
    bool bLobbyLineRefused = false;
    FString SeenLobbyIntent;
    uint32 SeenLobbyIntentSerial = 0;
    void CancelJoin();
    void BuildFrontend(ALDPlayerController& PC, UCanvasPanel& Canvas);
    void BuildWorld(UCanvasPanel& Canvas);
    void BuildConfirm(UCanvasPanel& Canvas, bool bFrontend);
    void TickFrontend(ALDPlayerController& PC);
    void TickWorld(ALDPlayerController& PC);
    void RefreshLobby(const ALDPlayerController& PC, const ALDGameState& Public);
    void RebuildRoster(const ALDGameState& Public,const FGuid& Self,bool bHost);
    const FLDDemoContentDefinitions* ResultDefinitions();
    void BuildBumper(UCanvasPanel& Canvas);
    void RefreshBumper(const ALDPlayerController& PC, const ALDGameState* Public, const FLDPublicMatchView* Match);
    void RefreshMenuStates();
    void BuildLobbyRules();
    LDTerms::FHowToKeys HowToKeys() const;
    // A design-pixel size (1080p reference) as a font size under the current text scale.
    int32 DesignPx(float Size) const;
    UTextBlock* DesignText(const FString& Value, float Size, const FLinearColor& Ink, LDUIFonts::ERole Role);
    void SetFrontendPage(bool bStart);
    void ShowStartPage(bool bShow);
    bool CloseStartPage();
    void OpenCodex();
    bool CloseCodex();
    void OpenHowTo();
    bool CloseHowTo();
    void ShowHowTo(int32 Index);
    void UpdateStartControls();
    void RestoreFrontendPage(ALDPlayerController& PC);
    void OpenMenu();
    void CloseMenu();
    void OpenConfirm(ELDRootConfirm Kind);
    void CloseConfirm();
    bool CloseMainPanelsExcept(ELDUIMainPanel Keep);
    bool ApplyPlayerName(ALDPlayerController& PC, FString& Name);
    bool TravelInFlight() const;
    ULDPanel* OpenMainPanel() const;
    UUserWidget* TextEditingOwner() const;
    bool EndTextEditing();
    ULDStartPageDraft* StartDraft() const;
    FString LocalSettingsProblem(const ALDPlayerController& PC) const;
    int32 Scaled(int32 Size) const;
    void ApplyTextScale(float Scale);
    UTextBlock* Label(const FString& Value, int32 Size, const FLinearColor& Color = FLinearColor(.9f, .94f, .96f));
    ULDCommandButton* MakeButton(const FString& Text, FName Name, TFunction<void()> Action, int32 Size = 18);
    ULDCommandButton* StyleRow(ULDCommandButton* Button, bool bPrimary);
    UWidget* PageTitle(const FString& Text);
    UEditableTextBox* MakeTextBox(const FString& Hint, FName Name);
    USizeBox* MakePage(UCanvasPanel& Canvas, float Width, UVerticalBox*& Content);
    // A picture filling the whole viewport (cropped, never stretched) under every page of this root; null with
    // LD_UI_BACKGROUND_MISSING when the texture is not there.
    UWidget* AddBackground(UCanvasPanel& Canvas, const TCHAR* AssetPath);
};
