#pragma once
#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "InputCoreTypes.h"
#include "Scalability.h"
#include "Character/LDCameraSettings.h"
#include "Audio/LDAudioTypes.h"
#include "Navigation/LDOrderTypes.h"
#include "UI/LDBuildPin.h"
#include "LDControlSettings.generated.h"

class ULDControlSettings;
class UGameUserSettings;
class FConfigCacheIni;
class IConsoleVariable;

// Migrated: an older schema was converted explicitly; its values are applied but not yet saved in the current schema.
enum class ELDLocalSettingsLoadStatus : uint8
{
    Loaded, Migrated, Missing, UnsupportedSchema, Corrupt, ReadFailed, InvalidStorage
};
enum class ELDLocalSettingsSaveStatus : uint8
{
    Saved, NoChanges, Invalid, WriteFailed, ReadbackFailed, RecoveryRequired
};
enum class ELDLocalSettingsPhase : uint8
{
    EditingDraft, ConfirmedApplied, PersistenceVerified
};

struct LOCKDOWN_API FLDLocalSettingsStorage
{
    static FLDLocalSettingsStorage User();
    static FLDLocalSettingsStorage Automation(const FGuid& Fixture);
    const FString& Filename() const { return Path; }
    bool IsValid() const { return !Path.IsEmpty(); }
    bool IsAutomation() const { return bAutomation; }
private:
    FString Path;
    bool bAutomation = false;
};

struct FLDLocalSettingsLoadResult
{
    ELDLocalSettingsLoadStatus Status = ELDLocalSettingsLoadStatus::ReadFailed;
    ULDControlSettings* Settings = nullptr;
    // A rejected binding set can still carry validated, unrelated camera/text/volume/minimap preferences and player name.
    ULDControlSettings* RecoverablePreferences = nullptr;
    FString Message;
};

struct FLDLocalSettingsSaveResult
{
    ELDLocalSettingsSaveStatus Status = ELDLocalSettingsSaveStatus::Invalid;
    FString Message;
    bool IsSaved() const { return Status == ELDLocalSettingsSaveStatus::Saved; }
};

// The player-editable display values (#331): window mode, resolution, frame-rate limit, VSync and overall quality,
// applied together on Display Apply.
struct LOCKDOWN_API FLDDisplaySettings
{
    EWindowMode::Type WindowMode = EWindowMode::WindowedFullscreen;
    FIntPoint Resolution = FIntPoint(1920, 1080);
    float FrameRateLimit = 0.f;
    bool bVSync = false;
    Scalability::FQualityLevels Quality;

    static FLDDisplaySettings Read(const UGameUserSettings& Settings);
    // Product defaults for "restore defaults" (VISION_AND_UI settings page): borderless desktop, unlimited FPS, default VSync & quality.
    // Live is not modified.
    static bool ProductDefaults(const UGameUserSettings& Live, FLDDisplaySettings& Out, FString& Error);
    bool operator==(const FLDDisplaySettings& Other) const;
    bool IsValid() const;
};

enum class ELDDisplaySettingsStatus : uint8
{
    Loaded, PersistenceVerified, Invalid, Unavailable, ApplyFailed, PersistenceFailed
};

struct FLDDisplaySettingsResult
{
    ELDDisplaySettingsStatus Status = ELDDisplaySettingsStatus::Unavailable;
    FString Message;
};

namespace LDLocalSettings
{
    LOCKDOWN_API bool ResolveConfigDestination(FConfigCacheIni& Cache, const FString& ConfigId,
        FString& Filename, FString& Error);
    LOCKDOWN_API FLDLocalSettingsSaveResult FlushAndVerifyDisplaySettingsFiles(
        FConfigCacheIni& Cache, const FString& SettingsFile, const FString& QualityFile,
        const FString& SettingsSection, const FLDDisplaySettings& Expected);
    LOCKDOWN_API FLDLocalSettingsSaveResult VerifyDisplaySettingsFile(
        const FString& SettingsFile, const FString& QualityFile, const FString& SettingsSection,
        const FLDDisplaySettings& Expected);
    // Scalability writes sg.ResolutionQuality straight into r.ScreenPercentage, but the engine treats 0 (the default: the
    // project's own screen percentage) as a no-op, so a render scale applied earlier stays until restart. For 0 this
    // drops the scalability-priority value of ScreenPercentage so the project default under it applies at once; other
    // values are applied by the engine. False when a scalability render scale is still in force for 0.
    LOCKDOWN_API bool ApplyRenderScale(IConsoleVariable& ScreenPercentage, float ResolutionQuality);
    // The only window the game uses: borderless at the desktop resolution, held as the confirmed mode. Only the fields
    // change (quality is kept, though the engine setters may adjust it); the caller applies the window.
    LOCKDOWN_API void HoldBorderlessDesktop(UGameUserSettings& Settings);
}

// The fixed modifier an action's key is pressed with. Keys only collide within one chord: 1 (build-page pick), Alt+1
// (quick pick) and Shift+1 (spawn choice) are three bindings.
enum class ELDKeyChord : uint8 { None, Alt, Shift };
struct FLDControlBinding
{
    FName Action;
    FString Label;
    FKey Key;
    bool Axis=false;
    ELDKeyChord Chord=ELDKeyChord::None;
    // Read by the HUD's contextual key press (ULDHUD::HandleContextualKeyPress), not mapped as an Enhanced Input action.
    bool Contextual=false;
};
// The contextual number-key actions in slot order (ULDHUD::HandleContextualKeyPress).
namespace LDControlActions
{
    // 1/2/3: an option of the build page's first open batch.
    LOCKDOWN_API TConstArrayView<FName> Picks();
    // Alt+1/2/3: the same pick from the field (quick pick).
    LOCKDOWN_API TConstArrayView<FName> QuickPicks();
    // Shift+1..5: a spawn candidate during a death wait.
    LOCKDOWN_API TConstArrayView<FName> Spawns();
}
// Which ground direction the minimap draws straight up (LDMinimap): the camera's ground forward, the own living body's
// facing (the camera's while there is no body) or world -Y. Saved as this value; any other stored value is rejected.
UENUM() enum class ELDMinimapOrientation : uint8 { Camera=0, Facing=1, North=2 };
// The local-preference groups the settings page restores one page at a time (VISION_AND_UI settings page); together they are exactly
// ResetLocalDefaults. Display values belong to UGameUserSettings and are restored through the display apply instead.
enum class ELDPreferenceGroup : uint8
{
    Audio,      // MasterVolume, MusicVolume, SfxVolume, UiVolume, AmbienceVolume
    Controls,   // Bindings, bQuickCast, bAutoAttackAfterCast, bSelfCastHold, GroundOverreach
    Camera,     // Zoom, bEdgePan, bStartFollowing, CameraPanCmPerSec
    Interface   // TextScale, InterfaceScale, MinimapOrientation, bShowNetworkDiagnostics, bShowFPS, combat effects and camera feedback, bFieldGuide
};
UCLASS()
class LOCKDOWN_API ULDControlSettings : public USaveGame
{
    GENERATED_BODY()
public:
    static constexpr int32 CurrentSchema = 34;
    static constexpr int32 MaxPlayerNameChars = 16;
    // Camera-only pan speed domain in cm/s, defined by the UI settings module (MOVEMENT_INPUT_AND_CAMERA local settings).
    static constexpr float MinCameraPanCmPerSec = 900;
    static constexpr float MaxCameraPanCmPerSec = 3600;
    static constexpr float MinInterfaceScale = .8f;
    static constexpr float MaxInterfaceScale = 1.1f;
    UPROPERTY(SaveGame) int32 Schema=CurrentSchema;
    UPROPERTY(SaveGame) TMap<FName,FKey> Bindings;
    UPROPERTY(SaveGame) bool bEdgePan=true;
    UPROPERTY(SaveGame) bool bStartFollowing=true;
    UPROPERTY(SaveGame) float TextScale=1;
    // The whole interface's size on top of the screen-size scale (schema 32); text size stays its own preference.
    UPROPERTY(SaveGame) float InterfaceScale=1;
    UPROPERTY(SaveGame) float Zoom=LDCamera::DefaultArmLength;
    // Empty means the player has not chosen a name yet; no default name is ever invented.
    UPROPERTY(SaveGame) FString PlayerName;
    // Linear 0..1 gain of the whole Demo sound output; 1, the default, applies no attenuation.
    UPROPERTY(SaveGame) float MasterVolume=1;
    // Linear 0..1 gain of the background music on top of the master volume. The 0.6 default is the user's decision (#94).
    UPROPERTY(SaveGame) float MusicVolume=.6f;
    // Linear 0..1 gains of the combat/world sounds and of the interface sounds on top of the master volume (AUDIO_AND_FEEL buses).
    UPROPERTY(SaveGame) float SfxVolume=1;
    UPROPERTY(SaveGame) float UiVolume=1;
    // Linear 0..1 gain of the ambience beds on top of the master volume; like the other sound buses it starts at 100 %.
    UPROPERTY(SaveGame) float AmbienceVolume=1;
    // Keyboard and edge pan speed of the camera only; it never changes world distances, vision or body speed.
    // The 1800 default is the coordinator's decision, not a balance-tested value.
    UPROPERTY(SaveGame) float CameraPanCmPerSec=1800;
    // Minimap presentation only; it never changes what the minimap may show. The Camera default is the user's decision.
    UPROPERTY(SaveGame) ELDMinimapOrientation MinimapOrientation=ELDMinimapOrientation::Camera;
    // Quick cast (on by default, APP_SPEC §3.1 & MOVEMENT_INPUT_AND_CAMERA ability targets): a < 0.18s tap casts at the
    // pointed visible unit or toward the pointer on release; holding >= 0.18s shows the aim preview and casts on release.
    UPROPERTY(SaveGame) bool bQuickCast=true;
    // Auto attack after a cast (on by default, the user's decision, MOVEMENT_INPUT_AND_CAMERA ability targets): once a non-queued Q/W cast order completes,
    // the owning client sends an ordinary attack order at the skill's unit target, or, for a ground/direction skill, at the
    // unit it was attacking before the cast while that unit is still visible. Client intent only; the server validates it.
    UPROPERTY(SaveGame) bool bAutoAttackAfterCast=true;
    // 自施技能长按预览 (schema 34, the user's decision, MOVEMENT_INPUT_AND_CAMERA ability targets): off by default, a self skill
    // fires on its key press; on, its key holds the self-range preview and the skill fires on release (the S0 hold).
    UPROPERTY(SaveGame) bool bSelfCastHold=false;
    // P1-B 地面投掷超射程规则 (拍板项 1, the user's decision): what a ground skill clicked beyond its range does, sent with each
    // ground cast order and read by its aim preview (LDOrderRules::GroundCastPlan). Smart, the default: a wall, mine, tape or
    // stake walks into range and lands on the click, every other ground skill casts at once on the range's rim.
    UPROPERTY(SaveGame) ELDGroundOverreach GroundOverreach=ELDGroundOverreach::Smart;
    UPROPERTY(SaveGame) bool bShowNetworkDiagnostics=false;
    UPROPERTY(SaveGame) bool bShowFPS=false;
    // Local presentation-only accessibility options; they never affect authority or replicated state.
    UPROPERTY(SaveGame) bool bReduceCombatEffects=false;
    UPROPERTY(SaveGame) bool bCameraShake=true;
    UPROPERTY(SaveGame) bool bColorblindMode=false;
    // 野外指引 (schema 33): the field's one goal line and the arrow at the own feet. On by default; presentation only.
    UPROPERTY(SaveGame) bool bFieldGuide=true;
    // P4-C Build Pin C1 (schema 31): the build pinned as the next match's 路标 on the blueprint page, local only (never sent
    // to the server, never read by a draw). No preference group owns it: restoring defaults keeps it, like the player name.
    FLDBuildPin BuildPin;
    const FLDBuildPin& GetBuildPin() const { return BuildPin; }
    // An empty pin clears it; an invalid one or a draft is refused with a reason.
    bool SetAppliedBuildPin(const FLDBuildPin& Pin, FString& Error);
    // The single Demo action registry; every binding, label and saved file uses it.
    static const TArray<FLDControlBinding>& Definitions();
    static FLDLocalSettingsLoadResult LoadLocalSettings(const FLDLocalSettingsStorage& Storage);
    static ULDControlSettings* CreateSessionSettings(const FLDLocalSettingsStorage& Storage);
    ULDControlSettings* CreateDraft() const;
    bool ApplyLocalSettings(const ULDControlSettings& Draft, FString& Error);
    FLDLocalSettingsSaveResult SaveLocalSettings();
    bool SetAppliedZoom(float Value, FString& Error);
    void UseRecommendedCameraZoom() { Zoom = LDCamera::DefaultArmLength; }
    // The applied volume of one bus (ELDAudioBus), linear 0..1; a draft or an out-of-range value is refused with a reason.
    bool SetAppliedBusVolume(ELDAudioBus Bus, float Value, FString& Error);
    float BusVolume(ELDAudioBus Bus) const;
    bool SetAppliedCameraPanSpeed(float Value, FString& Error);
    float GetCameraPanCmPerSec() const { return CameraPanCmPerSec; }
    bool SetAppliedMinimapOrientation(ELDMinimapOrientation Value, FString& Error);
    ELDMinimapOrientation GetMinimapOrientation() const { return MinimapOrientation; }
    bool GetQuickCast() const { return bQuickCast; }
    bool FieldGuideShown() const { return bFieldGuide; }
    bool GetAutoAttackAfterCast() const { return bAutoAttackAfterCast; }
    bool GetSelfCastHold() const { return bSelfCastHold; }
    ELDGroundOverreach GetGroundOverreach() const { return GroundOverreach; }
    // Player-facing name of an overreach rule (智能分化 / 全部锁最大射程瞬发 / 全部走近精准投放); empty for any other value.
    static FString GroundOverreachLabel(ELDGroundOverreach Value);
    // Player-facing name of an orientation (跟随镜头 / 跟随角色朝向 / 固定正北); empty for any other value.
    static FString MinimapOrientationLabel(ELDMinimapOrientation Value);
    void SetAppliedFollowing(bool Value);
    // Local format check; the name travels as the ?LDName= URL option and the session domain applies this same rule again.
    static bool ValidatePlayerName(const FString& Name, FString& Error);
    bool SetAppliedPlayerName(const FString& Name, FString& Error);
    void AllowRecoverySave() { bRecoveryRequired = false; }
    void RequireRecovery() { bRecoveryRequired = true; }
    bool NeedsRecovery() const { return bRecoveryRequired; }
    bool IsDirty() const { return Phase == ELDLocalSettingsPhase::ConfirmedApplied; }
    ELDLocalSettingsPhase GetPhase() const { return Phase; }
    FKey Key(FName Action) const;
    // The bound key's name, with its chord ("Shift+1").
    FString Label(FName Action) const;
    // The slot (index into Actions) whose bound key is Key; a bound digit also answers to its numpad twin. INDEX_NONE if none.
    int32 SlotOf(TConstArrayView<FName> Actions,const FKey& Key) const;
    // The keys of Actions in one label: "Shift+1/2/3" when they share a chord.
    FString SlotsLabel(TConstArrayView<FName> Actions) const;
    static ELDKeyChord ChordOf(FName Action);
    bool Rebind(FName Action,FKey NewKey,FString& Error,FString* OutSwappedLabel=nullptr);
    bool Valid() const;
    bool ValidateLocalSettings(FString& Error) const;
    bool ValidatePreferences(FString& Error) const;
    void ResetBindings();
    // Restores every preference group (keys, quick cast, auto attack after cast, camera including the pan speed, text, minimap orientation,
    // diagnostics, master and music volume); the player name is never cleared by a defaults reset. Display values belong to
    // UGameUserSettings; the settings panel restores them through the display apply.
    void ResetLocalDefaults();
    // Restores one group only; every other preference and the player name keep their values.
    void ResetPreferenceGroup(ELDPreferenceGroup Group);
private:
    void CopyPreferences(const ULDControlSettings& Other);
    FLDLocalSettingsStorage Storage;
    ELDLocalSettingsPhase Phase = ELDLocalSettingsPhase::EditingDraft;
    bool bRecoveryRequired = false;
};
