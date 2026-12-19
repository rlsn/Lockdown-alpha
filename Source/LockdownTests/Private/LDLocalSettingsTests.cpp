#include "UI/LDControlSettings.h"
#include "Character/LDCharacter.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "UI/LDTerms.h"
#include "Audio/LDAudioSubsystem.h"
#include "Framework/LDGameInstance.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Templates/UnrealTemplate.h"
#include <limits>
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    struct FLocalSettingsFixture
    {
        FAutomationTestBase& Test;
        FGuid Id = FGuid::NewGuid();
        FLDLocalSettingsStorage Storage = FLDLocalSettingsStorage::Automation(Id);
        FString DisplayFile = Storage.Filename() + TEXT(".ini");
        FString QualityFile = Storage.Filename() + TEXT(".quality.ini");
        // Message of the explicit fixture-write check.
        const TCHAR* WriteWhat = nullptr;

        explicit FLocalSettingsFixture(FAutomationTestBase& InTest, const TCHAR* InWriteWhat = TEXT("")) : Test(InTest), WriteWhat(InWriteWhat)
        {
            Test.TestTrue(TEXT("Create isolated fixture directory"),
                IFileManager::Get().MakeDirectory(*FPaths::GetPath(Storage.Filename()), true));
        }
        ~FLocalSettingsFixture()
        {
            for (const FString& Filename : { Storage.Filename(), DisplayFile, QualityFile })
            {
                auto& Files = IFileManager::Get();
                if (Files.FileExists(*Filename)) { Test.TestTrue(TEXT("Remove exact fixture file"), Files.Delete(*Filename, false, false, true)); }
                if (Files.DirectoryExists(*Filename)) { Test.TestTrue(TEXT("Remove exact empty failure fixture"), Files.DeleteDirectory(*Filename, false, false)); }
            }
        }
        bool Write(const TArray<uint8>& Bytes) { return Test.TestTrue(WriteWhat, FFileHelper::SaveArrayToFile(Bytes, *Storage.Filename())); }
        // Writes Bytes as the settings file, then loads it back.
        auto WriteLoad(const TArray<uint8>& Bytes) { Write(Bytes); return ULDControlSettings::LoadLocalSettings(Storage); }
    };

    // Schema 5 is the migratable layout without PlayerName, MasterVolume, CameraPanCmPerSec and MinimapOrientation, schema 6
    // the one without MasterVolume and the later fields, schema 7 the one without CameraPanCmPerSec and MinimapOrientation,
    // schema 8 the one without MinimapOrientation, schema 9 the one without QuickCast. Later schemas retain that order and
    // append only fields introduced by their version.
    constexpr uint32 NamelessFixtureSchema = 5;
    constexpr uint32 VolumelessFixtureSchema = 6;
    constexpr uint32 PanlessFixtureSchema = 7;
    constexpr uint32 OrientationlessFixtureSchema = 8;
    constexpr uint32 QuickCastlessFixtureSchema = 9;
    // Schema 10 writes every current preference; only its key list predates the innate D dash.
    constexpr uint32 DashlessFixtureSchema = 10;
    constexpr uint32 PreviousZoomFixtureSchema = 11;
constexpr uint32 NearZoomFixtureSchema = 12;
    // Schema 13 writes every current preference; only its key list predates the hold-Tab scoreboard.
    constexpr uint32 ScoreboardlessFixtureSchema = 13;
    constexpr uint32 DiagnosticslessFixtureSchema = 14;
    // Schema 15 writes every current preference; only its key list predates the playtest mark key.
    constexpr uint32 MarklessFixtureSchema = 15;
    // Schema 16 writes the current layout; its key list still holds the retired equipment-active keys Item1/Item2.
    constexpr uint32 ItemKeysFixtureSchema = 16;
    // Schema 17 writes every current preference except the auto attack after a cast.
    constexpr uint32 AutoAttacklessFixtureSchema = 17;
    // Schema 18 stores auto attack after a cast but predates the third active binding.
    constexpr uint32 SkillElessFixtureSchema = 18;
    // Schema 19 predates the music volume (#94).
    constexpr uint32 MusiclessFixtureSchema = 19;
    constexpr uint32 CombatFeelLessFixtureSchema = 21;
    constexpr uint32 CombatFeelFixtureSchema = 22;
    constexpr uint32 ColorblindlessFixtureSchema = 23;
    // Schema 25 predates the SFX and interface volumes.
    constexpr uint32 BuslessFixtureSchema = 25;
    constexpr uint32 AmbiencelessFixtureSchema = 27;
    // Schema 29 predates the ground-overreach rule (P1-B).
    constexpr uint32 OverreachlessFixtureSchema = 29;
    // Schema 30 predates the local build pin (P4-C).
    constexpr uint32 PinlessFixtureSchema = 30;
    // Schema 31 predates the interface size.
    constexpr uint32 ScalelessFixtureSchema = 31;
    // Schema 32 predates the 野外指引 switch and the big-map key.
    constexpr uint32 GuidelessFixtureSchema = 32;
    // Schema 33 predates the 自施技能长按预览 switch.
    constexpr uint32 SelfHoldlessFixtureSchema = 33;

    TArray<uint8> FixtureBytes(const ULDControlSettings& Values, uint32 Schema = ULDControlSettings::CurrentSchema, uint8 Edge = 1, bool Extra = false)
    {
        FBufferArchive Payload;
        uint8 Follow = Values.bStartFollowing ? 1 : 0;
        float Text = Values.TextScale, Zoom = Values.Zoom;
        int32 Count = Values.Bindings.Num();
        Payload << Edge << Follow << Text << Zoom;
        if (Schema != NamelessFixtureSchema) { FString Name = Values.PlayerName; Payload << Name; }
        if (Schema != NamelessFixtureSchema && Schema != VolumelessFixtureSchema) { float Volume = Values.MasterVolume; Payload << Volume; }
        if (Schema != NamelessFixtureSchema && Schema != VolumelessFixtureSchema && Schema != PanlessFixtureSchema)
        { float PanSpeed = Values.CameraPanCmPerSec; Payload << PanSpeed; }
        if (Schema != NamelessFixtureSchema && Schema != VolumelessFixtureSchema && Schema != PanlessFixtureSchema
            && Schema != OrientationlessFixtureSchema)
        { uint8 Orientation = uint8(Values.MinimapOrientation); Payload << Orientation; }
        if (Schema != NamelessFixtureSchema && Schema != VolumelessFixtureSchema && Schema != PanlessFixtureSchema
            && Schema != OrientationlessFixtureSchema && Schema != QuickCastlessFixtureSchema)
        { uint8 Quick = Values.bQuickCast ? 1 : 0; Payload << Quick; }
        if (Schema > DiagnosticslessFixtureSchema)
        { uint8 Network=Values.bShowNetworkDiagnostics?1:0, FPS=Values.bShowFPS?1:0; Payload << Network << FPS; }
        if (Schema > AutoAttacklessFixtureSchema) { uint8 AutoAttack = Values.bAutoAttackAfterCast ? 1 : 0; Payload << AutoAttack; }
        if (Schema > MusiclessFixtureSchema) { float Music = Values.MusicVolume; Payload << Music; }
        if (Schema >= CombatFeelFixtureSchema)
        {
            uint8 ReduceEffects=Values.bReduceCombatEffects?1:0, CameraShake=Values.bCameraShake?1:0;
            Payload << ReduceEffects << CameraShake;
        }
        if (Schema > ColorblindlessFixtureSchema)
        {
            uint8 Colorblind=Values.bColorblindMode?1:0;
            Payload << Colorblind;
        }
        if (Schema > BuslessFixtureSchema) { float Sfx = Values.SfxVolume, Ui = Values.UiVolume; Payload << Sfx << Ui; }
        if (Schema > AmbiencelessFixtureSchema) { float Ambience = Values.AmbienceVolume; Payload << Ambience; }
        if (Schema > OverreachlessFixtureSchema) { uint8 Overreach = uint8(Values.GroundOverreach); Payload << Overreach; }
        if (Schema > ScalelessFixtureSchema) { float Scale = Values.InterfaceScale; Payload << Scale; }
        if (Schema > GuidelessFixtureSchema) { uint8 Guide = Values.bFieldGuide ? 1 : 0; Payload << Guide; }
        if (Schema > SelfHoldlessFixtureSchema) { uint8 SelfHold = Values.bSelfCastHold ? 1 : 0; Payload << SelfHold; }
        if (Schema > PinlessFixtureSchema)
        {
            FString PinName = Values.BuildPin.Name, PinSource = Values.BuildPin.Source;
            int32 PinCount = Values.BuildPin.Cards.Num();
            Payload << PinName << PinSource << PinCount;
            for (const FLDBuildPinCard& Pinned : Values.BuildPin.Cards)
            {
                FString CardId = Pinned.CardId.ToString();
                uint8 PinSlot = Pinned.Slot;
                Payload << CardId << PinSlot;
            }
        }
        Payload << Count;
        for (const auto& Pair : Values.Bindings)
        {
            FString Action = Pair.Key.ToString(), Key = Pair.Value.GetFName().ToString();
            Payload << Action << Key;
        }
        if (Extra) { uint32 ForbiddenPayload = 123; Payload << ForbiddenPayload; }
        FBufferArchive Bytes;
        uint32 Magic = 0x4C444353, Checksum = FCrc::MemCrc32(Payload.GetData(), Payload.Num());
        Bytes << Magic << Schema << Checksum;
        Bytes.Append(Payload);
        return Bytes;
    }

    // Reads the schema field of the actual file, so a migration rewrite is proven on disk rather than in memory.
    bool FixtureFileSchema(const FString& Filename, uint32& Schema)
    {
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes, *Filename) || Bytes.Num() < 12) { return false; }
        FMemoryReader Reader(Bytes);
        uint32 Magic = 0;
        Reader << Magic << Schema;
        return !Reader.IsError() && Magic == 0x4C444353;
    }

    // Reproduces a file written by the retired schema-4 multi-registry layout, including its old action names.
    TArray<uint8> RetiredRegistryBytes(const TMap<FName, FKey>& Bindings, float TextScale, float Zoom, bool EdgePan)
    {
        FBufferArchive Payload;
        uint8 RetiredSelector = 6, Edge = EdgePan ? 1 : 0, Follow = 1;
        float Text = TextScale, SavedZoom = Zoom;
        int32 Count = Bindings.Num();
        Payload << RetiredSelector << Edge << Follow << Text << SavedZoom << Count;
        for (const auto& Pair : Bindings)
        {
            FString Action = Pair.Key.ToString(), Key = Pair.Value.GetFName().ToString();
            Payload << Action << Key;
        }
        FBufferArchive Bytes;
        uint32 Magic = 0x4C444353, Schema = 4, Checksum = FCrc::MemCrc32(Payload.GetData(), Payload.Num());
        Bytes << Magic << Schema << Checksum;
        Bytes.Append(Payload);
        return Bytes;
    }

    TMap<FName, FKey> RetiredLayoutBindings()
    {
        struct FRetired { const TCHAR* Action; FKey Key; };
        const FRetired Values[] = {
            { TEXT("Select"), EKeys::LeftMouseButton }, { TEXT("Navigate"), EKeys::RightMouseButton }, { TEXT("Attack"), EKeys::A },
            { TEXT("Skill1"), EKeys::F6 }, { TEXT("Skill2"), EKeys::W }, { TEXT("Skill3"), EKeys::E }, { TEXT("Skill4"), EKeys::R },
            { TEXT("Item1"), EKeys::One }, { TEXT("Item2"), EKeys::Two }, { TEXT("Item3"), EKeys::Three }, { TEXT("Item4"), EKeys::Four },
            { TEXT("Stop"), EKeys::S }, { TEXT("Sprint"), EKeys::LeftShift }, { TEXT("Inventory"), EKeys::I }, { TEXT("Development"), EKeys::P },
            { TEXT("PanUp"), EKeys::Up }, { TEXT("PanDown"), EKeys::Down }, { TEXT("PanLeft"), EKeys::Left }, { TEXT("PanRight"), EKeys::Right },
            { TEXT("Recenter"), EKeys::SpaceBar }, { TEXT("Follow"), EKeys::Home }, { TEXT("Zoom"), EKeys::MouseWheelAxis },
            { TEXT("Help"), EKeys::F1 }, { TEXT("Back"), EKeys::Escape } };
        TMap<FName, FKey> Bindings;
        for (const auto& Entry : Values) { Bindings.Add(Entry.Action, Entry.Key); }
        return Bindings;
    }

    const TCHAR* const RetiredActions[] = { TEXT("Attack"), TEXT("Development"), TEXT("Help"), TEXT("Inventory"), TEXT("Sprint"),
        TEXT("Skill3"), TEXT("Skill4"), TEXT("Skill5"), TEXT("Skill6"), TEXT("Item1"), TEXT("Item2"), TEXT("Item3"), TEXT("Item4"),
        TEXT("Context"), TEXT("Trade"), TEXT("Attributes") };

    // Checks the stored map itself: Key() never resolves unregistered names, so it cannot prove a retired entry is absent.
    bool HasExactDemoDefaults(const ULDControlSettings& Settings)
    {
        const auto& Registry = ULDControlSettings::Definitions();
        if (Settings.Bindings.Num() != Registry.Num()) { return false; }
        for (const auto& Binding : Registry)
        {
            const FKey* Bound = Settings.Bindings.Find(Binding.Action);
            if (!Bound || *Bound != Binding.Key) { return false; }
        }
        return true;
    }

    FLDDisplaySettings DisplayFixture()
    {
        FLDDisplaySettings Result;
        Result.bVSync = false;
        Result.Quality.SetFromSingleQualityLevel(1);
        return Result;
    }

    FString DisplayIni(const FLDDisplaySettings& Value)
    {
        return FString::Printf(
            TEXT("[/Script/Engine.GameUserSettings]\nbUseVSync=%s\nFullscreenMode=%d\nResolutionSizeX=%d\nResolutionSizeY=%d\nFrameRateLimit=%.2f\n"),
            Value.bVSync ? TEXT("True") : TEXT("False"),
            int32(Value.WindowMode),
            Value.Resolution.X,
            Value.Resolution.Y,
            double(Value.FrameRateLimit));
    }

    FString QualityIni(const FLDDisplaySettings& Value)
    {
        const auto& Q = Value.Quality;
        return FString::Printf(TEXT("[ScalabilityGroups]\nsg.ResolutionQuality=%.6f\nsg.ViewDistanceQuality=%d\n")
            TEXT("sg.AntiAliasingQuality=%d\nsg.ShadowQuality=%d\nsg.GlobalIlluminationQuality=%d\n")
            TEXT("sg.ReflectionQuality=%d\nsg.PostProcessQuality=%d\nsg.TextureQuality=%d\n")
            TEXT("sg.EffectsQuality=%d\nsg.FoliageQuality=%d\nsg.ShadingQuality=%d\nsg.LandscapeQuality=%d\n"),
            Q.ResolutionQuality, Q.ViewDistanceQuality, Q.AntiAliasingQuality, Q.ShadowQuality,
            Q.GlobalIlluminationQuality, Q.ReflectionQuality, Q.PostProcessQuality, Q.TextureQuality,
            Q.EffectsQuality, Q.FoliageQuality, Q.ShadingQuality, Q.LandscapeQuality);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsPersistenceTest, "Lockdown.Rules.LocalSettingsPersistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsPersistenceTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    const auto Invalid = FLDLocalSettingsStorage::Automation(FGuid());
    TestTrue(TEXT("Invalid fixture never resolves a real user path"), !Invalid.IsValid() && Invalid.IsAutomation());
    TestTrue(TEXT("Invalid fixture has a typed refusal"), ULDControlSettings::LoadLocalSettings(Invalid).Status == ELDLocalSettingsLoadStatus::InvalidStorage);
    const auto UserStorage = FLDLocalSettingsStorage::User();
    TestTrue(TEXT("The single user file is explicit and is not an automation fixture"), UserStorage.IsValid() && !UserStorage.IsAutomation());
    TestNotEqual(TEXT("Automation storage is distinct from the user file"), Fixture.Storage.Filename(), UserStorage.Filename());

    auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Missing and Loaded are distinct"), Loaded.Status == ELDLocalSettingsLoadStatus::Missing);
    auto* Applied = Loaded.Settings;
    if (!TestNotNull(TEXT("Missing file supplies a usable current registry"), Applied)) { return false; }
    TestTrue(TEXT("Missing defaults are not called persistence verified"), Applied->GetPhase() == ELDLocalSettingsPhase::ConfirmedApplied);
    TestTrue(TEXT("A missing file never invents a player name"), Applied->PlayerName.IsEmpty());
    auto* Draft = Applied->CreateDraft();
    Draft->TextScale = 1.25f;
    Draft->bEdgePan = false;
    Draft->MinimapOrientation = ELDMinimapOrientation::Facing;
    FString Error;
    TestTrue(TEXT("Draft binding change is legal"), Draft->Rebind(TEXT("Skill1"), EKeys::F6, Error));
    TestTrue(TEXT("EditingDraft cannot save"), Draft->SaveLocalSettings().Status == ELDLocalSettingsSaveStatus::Invalid);
    TestFalse(TEXT("A draft cannot set the applied player name"), Draft->SetAppliedPlayerName(TEXT("王小明"), Error));
    TestTrue(TEXT("A refused draft name leaves the draft unset"), Draft->PlayerName.IsEmpty());
    TestFalse(TEXT("Draft did not create a file"), IFileManager::Get().FileExists(*Fixture.Storage.Filename()));
    TestEqual(TEXT("Draft does not mutate applied preferences"), Applied->TextScale, 1.f);
    TestTrue(TEXT("Explicit Apply accepts a valid local draft"), Applied->ApplyLocalSettings(*Draft, Error));
    TestTrue(TEXT("ConfirmedApplied is dirty"), Applied->IsDirty());
    TestTrue(TEXT("Save is verified from the actual target file"), Applied->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("Only verified save clears dirty"), Applied->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Restart reads confirmed preferences"), Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings
        && Loaded.Settings->TextScale == 1.25f && !Loaded.Settings->bEdgePan && Loaded.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && Loaded.Settings->GetMinimapOrientation() == ELDMinimapOrientation::Facing);
    TestTrue(TEXT("An unset (empty) name is valid, saves and reloads as unset"), Loaded.Settings && Loaded.Settings->PlayerName.IsEmpty());
    const FString ChineseName = TEXT("王 小明");
    TestTrue(TEXT("The applied owner accepts a Chinese name with an inner space"), Applied->SetAppliedPlayerName(ChineseName, Error));
    TestTrue(TEXT("A chosen name is applied but not yet saved"), Applied->IsDirty());
    TestTrue(TEXT("The current schema saves the player name"), Applied->SaveLocalSettings().IsSaved());
    Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The current schema round trip keeps the exact Chinese name with every other preference"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings
        && Loaded.Settings->PlayerName.Equals(ChineseName, ESearchCase::CaseSensitive)
        && Loaded.Settings->TextScale == 1.25f && Loaded.Settings->Key(TEXT("Skill1")) == EKeys::F6);
    uint32 SavedSchema = 0;
    TestTrue(TEXT("The verified file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    TestFalse(TEXT("An invalid name is refused on the applied owner"), Applied->SetAppliedPlayerName(TEXT("王小明?"), Error));
    TestTrue(TEXT("A refused name keeps the applied name and explains why"),
        Applied->PlayerName.Equals(ChineseName, ESearchCase::CaseSensitive) && !Error.IsEmpty());

    TArray<uint8> Before, After;
    TestTrue(TEXT("Read verified bytes"), FFileHelper::LoadFileToArray(Before, *Fixture.Storage.Filename()));
    Draft->Zoom = std::numeric_limits<float>::quiet_NaN();
    TestFalse(TEXT("Apply rejects NaN before mutating owner"), Applied->ApplyLocalSettings(*Draft, Error));
    TestEqual(TEXT("Rejected draft keeps applied zoom"), Applied->Zoom, LDCamera::DefaultArmLength);
    Applied->Bindings.Add(TEXT("RetiredAction"), EKeys::F8);
    TestFalse(TEXT("Raw unknown binding cannot resolve"), Applied->Key(TEXT("RetiredAction")).IsValid());
    TestTrue(TEXT("Unknown binding refuses save"), Applied->SaveLocalSettings().Status == ELDLocalSettingsSaveStatus::Invalid);
    TestTrue(TEXT("Invalid save preserves confirmed disk bytes"), FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
    Applied->ResetBindings();
    TestTrue(TEXT("Binding recovery does not reset other preferences or the name"), Applied->TextScale == 1.25f && !Applied->bEdgePan
        && Applied->PlayerName.Equals(ChineseName, ESearchCase::CaseSensitive));
    Applied->PlayerName = TEXT(" 王小明");
    const auto RefusedName = Applied->SaveLocalSettings();
    TestTrue(TEXT("A raw invalid non-empty name refuses save with an explicit name error"),
        RefusedName.Status == ELDLocalSettingsSaveStatus::Invalid && RefusedName.Message.Contains(TEXT("名称")));
    TestTrue(TEXT("Invalid-name save preserves confirmed disk bytes"), FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
    Applied->PlayerName = ChineseName;

    Applied->RequireRecovery();
    TestTrue(TEXT("Recovery gate prevents automatic replacement"), Applied->SaveLocalSettings().Status == ELDLocalSettingsSaveStatus::RecoveryRequired);
    Applied->AllowRecoverySave();
    TestTrue(TEXT("Explicit recovery can persist valid applied values"), Applied->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("Remove only the fixture's saved file"), IFileManager::Get().Delete(*Fixture.Storage.Filename(), false, false, true));
    TestTrue(TEXT("Load consults disk, not the still-live settings object"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Missing);
    TestTrue(TEXT("Create a directory at the exact fixture filename"), IFileManager::Get().MakeDirectory(*Fixture.Storage.Filename(), false));
    TestTrue(TEXT("Unreadable path is ReadFailed, not Missing or defaults"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::ReadFailed);
    TestTrue(TEXT("Write failure is typed and never marked saved"), Applied->SaveLocalSettings().Status == ELDLocalSettingsSaveStatus::WriteFailed);
    TestTrue(TEXT("Write failure retains applied dirty preferences"), Applied->IsDirty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsRejectionTest, "Lockdown.Rules.LocalSettingsRejectionAndRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsRejectionTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit malformed-data fixture"));
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->TextScale = 1.25f;
    Values->Zoom = 1600;
    auto ExpectRejected = [&](ELDLocalSettingsLoadStatus Expected)
    {
        const auto Result = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
        TestTrue(TEXT("Load reports the exact rejection family"), Result.Status == Expected);
        TestNull(TEXT("Rejected data is not returned as an applied settings object"), Result.Settings);
    };
    Fixture.Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema + 1));
    ExpectRejected(ELDLocalSettingsLoadStatus::UnsupportedSchema);
    Fixture.Write(FixtureBytes(*Values, 3));
    ExpectRejected(ELDLocalSettingsLoadStatus::UnsupportedSchema);
    Fixture.Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 2));
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    Fixture.Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 1, true));
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    auto Corrupt = FixtureBytes(*Values);
    Corrupt.Last() ^= 1;
    Fixture.Write(Corrupt);
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    TArray<uint8> Readback;
    TestTrue(TEXT("Corrupt load leaves the user's bytes untouched"),
        FFileHelper::LoadFileToArray(Readback, *Fixture.Storage.Filename()) && Readback == Corrupt);
    TArray<uint8> Oversized;
    Oversized.Init(0, 65537);
    Fixture.Write(Oversized);
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    for (float BadZoom : { 1299.f, 2401.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
    {
        Values->Zoom = BadZoom;
        Fixture.Write(FixtureBytes(*Values));
        ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    }
    Values->Zoom = 1600;
    Values->TextScale = .99f;
    Fixture.Write(FixtureBytes(*Values));
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    Values->TextScale = 1.25f;
    for (FKey InvalidKey : { EKeys::Gamepad_FaceButton_Bottom, EKeys::MouseScrollDown, EKeys::Escape, EKeys::W })
    {
        Values->Bindings[TEXT("Skill1")] = InvalidKey;
        Fixture.Write(FixtureBytes(*Values));
        ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    }
    Values->ResetBindings();
    // Local name rule: Chinese, letters, digits and an inner space up to the limit; nothing that can break the ?Name= option.
    FString NameError, Smile, LoneSurrogate = TEXT("王");
    Smile.AppendChar(TCHAR(0xD83D));
    Smile.AppendChar(TCHAR(0xDE00));
    LoneSurrogate.AppendChar(TCHAR(0xD83D));
    for (const FString& ValidName : { FString(TEXT("王小明")), FString(TEXT("Player 1")),
        FString::ChrN(ULDControlSettings::MaxPlayerNameChars, TEXT('王')), FString::ChrN(ULDControlSettings::MaxPlayerNameChars - 1, TEXT('王')) + Smile })
    { TestTrue(TEXT("A valid name passes the local rule; a surrogate pair counts as one character"), ULDControlSettings::ValidatePlayerName(ValidName, NameError) && NameError.IsEmpty()); }
    for (const FString& InvalidName : { FString(), FString(TEXT(" 王小明")), FString(TEXT("王小明 ")), FString::ChrN(ULDControlSettings::MaxPlayerNameChars + 1, TEXT('王')),
        FString(TEXT("a?b")), FString(TEXT("a=b")), FString(TEXT("a#b")), FString(TEXT("a/b")), FString(TEXT("a\\b")), FString(TEXT("a:b")), FString(TEXT("a%b")),
        FString(TEXT("a&b")), FString(TEXT("a\"b")), FString(TEXT("a'b")), FString(TEXT("a<b")), FString(TEXT("a>b")), FString(TEXT("a|b")), FString(TEXT("a\tb")), LoneSurrogate })
    {
        TestFalse(TEXT("An empty, padded, overlong, reserved-character, control or broken name fails the local rule"), ULDControlSettings::ValidatePlayerName(InvalidName, NameError));
        TestFalse(TEXT("Every name rejection explains itself"), NameError.IsEmpty());
    }
    for (const TCHAR* BadName : { TEXT(" 王小明"), TEXT("王小明?"), TEXT("a\tb") })
    {
        Values->PlayerName = BadName;
        const auto NameRejected = Fixture.WriteLoad(FixtureBytes(*Values));
        TestTrue(TEXT("A saved invalid name rejects the whole file explicitly, without recovery data"),
            NameRejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !NameRejected.Settings && !NameRejected.RecoverablePreferences
            && NameRejected.Message.Contains(TEXT("名称")));
    }
    FString NulName = TEXT("ab");
    NulName[1] = TCHAR(0);
    Values->PlayerName = NulName;
    Fixture.Write(FixtureBytes(*Values));
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    Values->PlayerName = TEXT("王小明");
    Values->Bindings.Remove(TEXT("Stop"));
    Values->Bindings.Add(TEXT("Development"), EKeys::P);
    const auto UnknownBindings = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    const auto Rejected = Fixture.WriteLoad(UnknownBindings);
    TestTrue(TEXT("Retired binding names have recovery data, never success"),
        Rejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !Rejected.Settings && Rejected.RecoverablePreferences);
    TestTrue(TEXT("The rejection names the retired and missing actions"),
        Rejected.Message.Contains(TEXT("Development")) && Rejected.Message.Contains(TEXT("Stop")));
    TestTrue(TEXT("Recovery data never carries a rejected binding name"),
        Rejected.RecoverablePreferences && !Rejected.RecoverablePreferences->Bindings.Contains(TEXT("Development")));
    TestTrue(TEXT("Recovery data keeps the validated player name"),
        Rejected.RecoverablePreferences && Rejected.RecoverablePreferences->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));
    auto* Instance = NewObject<ULDGameInstance>();
    auto* Recovered = Instance->UseIsolatedLocalSettings(Fixture.Id);
    TestTrue(TEXT("Recovery preserves validated unrelated preferences"),
        Recovered->TextScale == 1.25f && Recovered->Zoom == 1600 && !Recovered->bEdgePan);
    TestTrue(TEXT("Recovery keeps the validated player name in the session settings"),
        Recovered->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));
    TestTrue(TEXT("Runtime bindings require explicit replacement approval"), Recovered->NeedsRecovery() && Recovered->Valid());
    TestFalse(TEXT("Retired action cannot reappear at runtime"), Recovered->Bindings.Contains(TEXT("Development")));
    TestTrue(TEXT("Session bindings are exactly the Demo defaults, including the missing action"), HasExactDemoDefaults(*Recovered));
    TestTrue(TEXT("Travel does not silently replace a corrupt file"),
        Instance->FlushLocalSettings().Status == ELDLocalSettingsSaveStatus::RecoveryRequired);
    TestTrue(TEXT("Rejected auto-flush kept exact bad bytes"),
        FFileHelper::LoadFileToArray(Readback, *Fixture.Storage.Filename()) && Readback == UnknownBindings);
    TestTrue(TEXT("Explicit recovery succeeds"), Instance->ConfirmLocalSettingsRecovery().IsSaved());
    const auto Confirmed = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Recovered file keeps camera/text and current registry"),
        Confirmed.Status == ELDLocalSettingsLoadStatus::Loaded && Confirmed.Settings && Confirmed.Settings->Zoom == 1600
        && Confirmed.Settings->TextScale == 1.25f && !Confirmed.Settings->bEdgePan && Confirmed.Settings->Valid());
    TestTrue(TEXT("Confirmed recovery writes the validated player name back"),
        Confirmed.Settings && Confirmed.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));

    // A schema-4 file from the retired multi-registry layout is incompatible: nothing is migrated, prefs use recovery.
    auto RetiredBindings = RetiredLayoutBindings();
    const auto RetiredFile = RetiredRegistryBytes(RetiredBindings, 1.25f, 1650, false);
    const auto Retired = Fixture.WriteLoad(RetiredFile);
    TestTrue(TEXT("Retired registry schema is an explicit incompatibility, never Loaded"),
        Retired.Status == ELDLocalSettingsLoadStatus::UnsupportedSchema && !Retired.Settings);
    for (const TCHAR* Name : { TEXT("Attack"), TEXT("Development"), TEXT("Help"), TEXT("Inventory"), TEXT("Item3"),
        TEXT("Item4"), TEXT("Skill3"), TEXT("Skill4"), TEXT("Sprint") })
    { TestTrue(TEXT("The incompatibility names every retired action"), Retired.Message.Contains(Name)); }
    TestTrue(TEXT("Retired bindings are not migrated into recovery data"), Retired.RecoverablePreferences
        && Retired.RecoverablePreferences->Valid() && HasExactDemoDefaults(*Retired.RecoverablePreferences));
    auto* RetiredInstance = NewObject<ULDGameInstance>();
    auto* RetiredSession = RetiredInstance->UseIsolatedLocalSettings(Fixture.Id);
    TestTrue(TEXT("Valid camera and text preferences from the retired file are kept for the session"),
        RetiredSession->TextScale == 1.25f && RetiredSession->Zoom == 1650 && !RetiredSession->bEdgePan);
    TestTrue(TEXT("Retired layout requires explicit replacement"), RetiredSession->NeedsRecovery() && RetiredSession->Valid());
    TestTrue(TEXT("No surviving action name is partially migrated"), HasExactDemoDefaults(*RetiredSession));
    for (const TCHAR* Name : RetiredActions)
    { TestFalse(TEXT("Retired actions stay absent from the binding map after recovery"), RetiredSession->Bindings.Contains(Name)); }
    TestTrue(TEXT("Automatic flush keeps the retired file byte-identical"),
        RetiredInstance->FlushLocalSettings().Status == ELDLocalSettingsSaveStatus::RecoveryRequired
        && FFileHelper::LoadFileToArray(Readback, *Fixture.Storage.Filename()) && Readback == RetiredFile);
    TestTrue(TEXT("Confirmed recovery replaces it with the current schema"), RetiredInstance->ConfirmLocalSettingsRecovery().IsSaved());
    const auto Replaced = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Replacement loads with kept preferences and Demo bindings"),
        Replaced.Status == ELDLocalSettingsLoadStatus::Loaded && Replaced.Settings && Replaced.Settings->Zoom == 1650
        && Replaced.Settings->Key(TEXT("Skill1")) == EKeys::Q && !Replaced.Settings->Bindings.Contains(TEXT("Sprint")));
    const auto RetiredInvalid = Fixture.WriteLoad(RetiredRegistryBytes(RetiredBindings, 1.25f, 9999, false));
    TestTrue(TEXT("Invalid preferences in a retired file are not offered for recovery"),
        RetiredInvalid.Status == ELDLocalSettingsLoadStatus::UnsupportedSchema && !RetiredInvalid.Settings && !RetiredInvalid.RecoverablePreferences);
    auto DamagedRetired = RetiredRegistryBytes(RetiredBindings, 1.25f, 1650, false);
    DamagedRetired.Last() ^= 1;
    Fixture.Write(DamagedRetired);
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);

    // Schema 5 predates PlayerName: explicit migration keeps its valid bindings and preferences and leaves the name unset.
    auto* Previous = NewObject<ULDControlSettings>();
    Previous->ResetBindings();
    Previous->Bindings[TEXT("Skill1")] = EKeys::F6;
    Previous->TextScale = 1.25f;
    Previous->Zoom = 1550;
    Previous->bStartFollowing = false;
    const auto PreviousFile = FixtureBytes(*Previous, NamelessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(PreviousFile);
    TestTrue(TEXT("A schema 5 file is an explicit successful migration, never plain Loaded"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && !Migrated.RecoverablePreferences);
    TestTrue(TEXT("Migration keeps every valid binding and preference"), Migrated.Settings && Migrated.Settings->Valid()
        && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Migrated.Settings->TextScale == 1.25f && Migrated.Settings->Zoom == 1550
        && !Migrated.Settings->bEdgePan && !Migrated.Settings->bStartFollowing);
    TestTrue(TEXT("Migration never invents a player name"), Migrated.Settings && Migrated.Settings->PlayerName.IsEmpty());
    TestTrue(TEXT("Migrated values are applied and dirty, not persistence verified or recovery gated"), Migrated.Settings
        && Migrated.Settings->GetPhase() == ELDLocalSettingsPhase::ConfirmedApplied && !Migrated.Settings->NeedsRecovery());
    TestTrue(TEXT("The migration message asks for a name before Host or Join"),
        Migrated.Message.Contains(TEXT("迁移")) && Migrated.Message.Contains(TEXT("名称")));
    TestTrue(TEXT("Loading never rewrites the schema 5 file"),
        FFileHelper::LoadFileToArray(Readback, *Fixture.Storage.Filename()) && Readback == PreviousFile);
    auto* MigratedInstance = NewObject<ULDGameInstance>();
    auto* MigratedSession = MigratedInstance->UseIsolatedLocalSettings(Fixture.Id);
    TestTrue(TEXT("The game instance activates the migrated values without a recovery gate"), MigratedSession
        && !MigratedSession->NeedsRecovery() && MigratedSession->IsDirty() && MigratedSession->Key(TEXT("Skill1")) == EKeys::F6
        && MigratedSession->Zoom == 1550 && MigratedSession->PlayerName.IsEmpty());
    TestEqual(TEXT("The game instance reports the migration message"), MigratedInstance->GetLocalSettingsMessage(), Migrated.Message);
    TestTrue(TEXT("The next flush writes the migrated values"), MigratedInstance->FlushLocalSettings().IsSaved());
    uint32 UpgradedSchema = 0;
    TestTrue(TEXT("The flushed file uses the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), UpgradedSchema) && UpgradedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Upgraded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The rewritten file loads as current with the migrated values and an unset name"),
        Upgraded.Status == ELDLocalSettingsLoadStatus::Loaded && Upgraded.Settings && Upgraded.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && Upgraded.Settings->Zoom == 1550 && !Upgraded.Settings->bStartFollowing && Upgraded.Settings->PlayerName.IsEmpty());
    Previous->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto PreviousRejected = Fixture.WriteLoad(FixtureBytes(*Previous, NamelessFixtureSchema, 0));
    TestTrue(TEXT("A schema 5 file with a retired action keeps the existing rejection and recovery path"),
        PreviousRejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !PreviousRejected.Settings && PreviousRejected.RecoverablePreferences
        && PreviousRejected.RecoverablePreferences->PlayerName.IsEmpty() && PreviousRejected.Message.Contains(TEXT("Development")));
    Previous->Bindings.Remove(TEXT("Development"));
    Previous->Zoom = 9999;
    const auto PreviousInvalid = Fixture.WriteLoad(FixtureBytes(*Previous, NamelessFixtureSchema, 0));
    TestTrue(TEXT("Invalid schema 5 preferences are rejected, never migrated or offered for recovery"),
        PreviousInvalid.Status == ELDLocalSettingsLoadStatus::Corrupt && !PreviousInvalid.Settings && !PreviousInvalid.RecoverablePreferences);
    auto DamagedPrevious = PreviousFile;
    DamagedPrevious.Last() ^= 1;
    Fixture.Write(DamagedPrevious);
    ExpectRejected(ELDLocalSettingsLoadStatus::Corrupt);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsMusicVolumeTest, "Lockdown.Rules.LocalSettingsMusicVolume",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsMusicVolumeTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit music fixture"));
    auto OnDisk = [&](const TArray<uint8>& Expected) { TArray<uint8> Actual; return FFileHelper::LoadFileToArray(Actual, *Fixture.Storage.Filename()) && Actual == Expected; };
    FString Error;

    // The user's default (#94: "add bgm volume in audio settings, with a default of 60"), stored next to the master volume.
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestEqual(TEXT("The default music volume is 60%"), Applied->MusicVolume, .6f);
    TestEqual(TEXT("The music default leaves the master volume full"), Applied->MasterVolume, 1.f);
    TestTrue(TEXT("The applied owner accepts a non-default music volume and marks it unsaved"),
        Applied->SetAppliedBusVolume(ELDAudioBus::Music, .35f, Error) && Error.IsEmpty() && Applied->IsDirty() && Applied->MasterVolume == 1.f);
    TestTrue(TEXT("The music volume is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores the exact music volume"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->MusicVolume == .35f
        && Loaded.Settings->MasterVolume == 1.f);

    auto* Draft = Applied->CreateDraft();
    TestFalse(TEXT("A draft cannot set the applied music volume"), Draft->SetAppliedBusVolume(ELDAudioBus::Music, .5f, Error));
    TestTrue(TEXT("A refused draft music volume is explained and leaves the draft unchanged"), !Error.IsEmpty() && Draft->MusicVolume == .35f);
    for (float Invalid : { std::numeric_limits<float>::quiet_NaN(), -.01f, 1.01f, std::numeric_limits<float>::infinity() })
    {
        TestFalse(TEXT("A non-finite or out-of-range music volume is refused"), Applied->SetAppliedBusVolume(ELDAudioBus::Music, Invalid, Error));
        TestTrue(TEXT("A refused music volume is explained and keeps the applied value"), !Error.IsEmpty() && Applied->MusicVolume == .35f);
    }
    TestTrue(TEXT("Silent music is supported"), Applied->SetAppliedBusVolume(ELDAudioBus::Music, 0.f, Error) && Applied->MusicVolume == 0.f);
    TestTrue(TEXT("Full music is supported"), Applied->SetAppliedBusVolume(ELDAudioBus::Music, 1.f, Error) && Applied->MusicVolume == 1.f);
    Applied->ResetPreferenceGroup(ELDPreferenceGroup::Audio);
    TestTrue(TEXT("Restoring the audio page returns the music volume to 60%"), Applied->MusicVolume == .6f && Applied->MasterVolume == 1.f);
    // The SFX and interface buses: applied, saved and read back on their own, restored with the audio page.
    TestTrue(TEXT("SFX and interface volumes start at 100%"), Applied->SfxVolume == 1.f && Applied->UiVolume == 1.f);
    TestTrue(TEXT("The SFX and interface volumes apply"), Applied->SetAppliedBusVolume(ELDAudioBus::Sfx, .4f, Error)
        && Applied->SetAppliedBusVolume(ELDAudioBus::UI, .25f, Error) && Applied->BusVolume(ELDAudioBus::Sfx) == .4f
        && Applied->BusVolume(ELDAudioBus::UI) == .25f && Applied->MusicVolume == .6f);
    TestTrue(TEXT("The SFX and interface volumes save"), Applied->SaveLocalSettings().IsSaved());
    {
        const FLDLocalSettingsLoadResult Buses = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
        TestTrue(TEXT("The SFX and interface volumes load back"), Buses.Status == ELDLocalSettingsLoadStatus::Loaded && Buses.Settings
            && Buses.Settings->SfxVolume == .4f && Buses.Settings->UiVolume == .25f);
    }
    Applied->ResetPreferenceGroup(ELDPreferenceGroup::Audio);
    TestTrue(TEXT("Restoring the audio page returns SFX and interface to 100%"), Applied->SfxVolume == 1.f && Applied->UiVolume == 1.f);
    // The ambience bus: starts at 100 %, applies, saves and loads back on its own, restored with the audio page.
    TestTrue(TEXT("The ambience volume starts at 100%"), Applied->AmbienceVolume == 1.f);
    TestTrue(TEXT("The ambience volume applies"), Applied->SetAppliedBusVolume(ELDAudioBus::Ambience, .3f, Error)
        && Applied->BusVolume(ELDAudioBus::Ambience) == .3f && Applied->SfxVolume == 1.f);
    TestTrue(TEXT("The ambience volume saves"), Applied->SaveLocalSettings().IsSaved());
    {
        const FLDLocalSettingsLoadResult Ambience = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
        TestTrue(TEXT("The ambience volume loads back"), Ambience.Status == ELDLocalSettingsLoadStatus::Loaded && Ambience.Settings
            && Ambience.Settings->AmbienceVolume == .3f);
    }
    Applied->ResetPreferenceGroup(ELDPreferenceGroup::Audio);
    TestTrue(TEXT("Restoring the audio page returns the ambience to 100%"), Applied->AmbienceVolume == 1.f);

    // A saved music volume outside 0..1 rejects the whole file, which is left alone.
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    for (float Bad : { 1.5f, -.01f, std::numeric_limits<float>::quiet_NaN() })
    {
        Values->MusicVolume = Bad;
        const auto BadFile = FixtureBytes(*Values);
        const auto BadLoad = Fixture.WriteLoad(BadFile);
        TestTrue(TEXT("An invalid saved music volume makes the file Corrupt"),
            BadLoad.Status == ELDLocalSettingsLoadStatus::Corrupt && !BadLoad.Settings && !BadLoad.RecoverablePreferences
            && BadLoad.Message.Contains(TEXT("音乐音量")));
        TestTrue(TEXT("Rejecting a saved music volume leaves the file byte-identical"), OnDisk(BadFile));
    }

    // Schema 19 predates the music volume: the migration keeps everything it stored and uses the 60% default.
    Values->Bindings[TEXT("Skill1")] = EKeys::F6;
    Values->MasterVolume = .4f;
    Values->bAutoAttackAfterCast = false;
    // Never written by the schema 19 layout.
    Values->MusicVolume = .1f;
    const auto MusiclessFile = FixtureBytes(*Values, MusiclessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(MusiclessFile);
    TestTrue(TEXT("A schema 19 file migrates with its master volume, bindings and auto attack kept and music at 60%"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->Valid()
        && Migrated.Settings->MusicVolume == .6f && Migrated.Settings->MasterVolume == .4f
        && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6 && !Migrated.Settings->GetAutoAttackAfterCast()
        && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive) && Migrated.Settings->IsDirty());
    TestTrue(TEXT("The schema 19 migration message names the music default"), Migrated.Message.Contains(TEXT("音乐音量使用默认值 60%")));
    TestTrue(TEXT("Loading never rewrites the schema 19 file"), OnDisk(MusiclessFile));
    TestTrue(TEXT("The migrated settings save with verification"), Migrated.Settings && Migrated.Settings->SaveLocalSettings().IsSaved());
    const auto Upgraded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The rewritten file loads as current with the music default"),
        Upgraded.Status == ELDLocalSettingsLoadStatus::Loaded && Upgraded.Settings && Upgraded.Settings->MusicVolume == .6f
        && Upgraded.Settings->MasterVolume == .4f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsCombatFeedbackTest, "Lockdown.Rules.LocalSettingsCombatFeedback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsCombatFeedbackTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit combat feedback fixture"));
    auto OnDisk = [&](const TArray<uint8>& Expected) { TArray<uint8> Actual; return FFileHelper::LoadFileToArray(Actual, *Fixture.Storage.Filename()) && Actual == Expected; };
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestFalse(TEXT("Combat effects are full strength by default"), Applied->bReduceCombatEffects);
    TestTrue(TEXT("Camera shake is enabled by default"), Applied->bCameraShake);
    TestFalse(TEXT("Colorblind mode is off by default"), Applied->bColorblindMode);
    Applied->bReduceCombatEffects = true;
    Applied->bCameraShake = false;
    Applied->bColorblindMode = true;
    TestTrue(TEXT("The combat feedback and colorblind preferences save and round-trip"),
        Applied->SaveLocalSettings().IsSaved());
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The saved combat feedback and colorblind preferences load exactly"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings
        && Loaded.Settings->bReduceCombatEffects && !Loaded.Settings->bCameraShake && Loaded.Settings->bColorblindMode);
    if (!Loaded.Settings) { return false; }
    Loaded.Settings->ResetPreferenceGroup(ELDPreferenceGroup::Interface);
    TestTrue(TEXT("Restoring the interface page resets combat feedback and colorblind preferences"),
        !Loaded.Settings->bReduceCombatEffects && Loaded.Settings->bCameraShake && !Loaded.Settings->bColorblindMode);

    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->MusicVolume = .35f;
    Values->Bindings.Add(TEXT("Details"),EKeys::F11);
    Values->bReduceCombatEffects = true;
    Values->bCameraShake = false;
    const auto PreviousFile = FixtureBytes(*Values, CombatFeelLessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(PreviousFile);
    TestTrue(TEXT("Schema 21 keeps music and the details binding, defaulting combat preferences"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings
        && Migrated.Settings->MusicVolume == .35f
        && !Migrated.Settings->bReduceCombatEffects && Migrated.Settings->bCameraShake
        && Migrated.Settings->Key(TEXT("Details"))==EKeys::F11);
    TestTrue(TEXT("Schema 21 migration explains defaults without rewriting the file"),
        Migrated.Message.Contains(TEXT("降低战斗特效关闭")) && OnDisk(PreviousFile));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsMasterVolumeTest, "Lockdown.Rules.LocalSettingsMasterVolume",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsMasterVolumeTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit volume fixture"));
    auto OnDisk = [&](const TArray<uint8>& Expected) { TArray<uint8> Actual; return FFileHelper::LoadFileToArray(Actual, *Fixture.Storage.Filename()) && Actual == Expected; };
    uint32 SavedSchema = 0;
    FString Error;

    // The current schema stores the volume itself: save, then restore it exactly.
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestEqual(TEXT("The default master volume is full, without attenuation"), Applied->MasterVolume, 1.f);
    TestTrue(TEXT("The applied owner accepts a non-default volume and marks it unsaved"),
        Applied->SetAppliedBusVolume(ELDAudioBus::Master, .35f, Error) && Error.IsEmpty() && Applied->IsDirty());
    TestTrue(TEXT("The volume is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("The verified file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores the exact volume as persistence verified"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->MasterVolume == .35f
        && Loaded.Settings->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);

    // Only finite 0..1 values reach the applied owner; a draft never takes one.
    auto* Draft = Applied->CreateDraft();
    TestFalse(TEXT("A draft cannot set the applied volume"), Draft->SetAppliedBusVolume(ELDAudioBus::Master, .5f, Error));
    TestTrue(TEXT("A refused draft volume is explained and leaves the draft unchanged"), !Error.IsEmpty() && Draft->MasterVolume == .35f);
    for (float Invalid : { std::numeric_limits<float>::quiet_NaN(), -.01f, 1.01f, std::numeric_limits<float>::infinity() })
    {
        TestFalse(TEXT("A non-finite or out-of-range volume is refused"), Applied->SetAppliedBusVolume(ELDAudioBus::Master, Invalid, Error));
        TestTrue(TEXT("A refused volume is explained and keeps the applied value"), !Error.IsEmpty() && Applied->MasterVolume == .35f);
    }
    TestTrue(TEXT("Refused volumes never mark the verified owner dirty"), Applied->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    TestTrue(TEXT("Silence is a supported volume"), Applied->SetAppliedBusVolume(ELDAudioBus::Master, 0.f, Error) && Applied->MasterVolume == 0.f);
    TestTrue(TEXT("Full volume is a supported volume"), Applied->SetAppliedBusVolume(ELDAudioBus::Master, 1.f, Error) && Applied->MasterVolume == 1.f);

    // Restoring local defaults covers the volume but never the player name.
    TestTrue(TEXT("Prepare a chosen name"), Applied->SetAppliedPlayerName(TEXT("王小明"), Error));
    TestTrue(TEXT("Prepare a non-default volume"), Applied->SetAppliedBusVolume(ELDAudioBus::Master, .2f, Error));
    Applied->ResetLocalDefaults();
    TestTrue(TEXT("Restoring local defaults returns the volume to full and keeps the player name"),
        Applied->MasterVolume == GetDefault<ULDControlSettings>()->MasterVolume && Applied->MasterVolume == 1.f
        && Applied->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive) && Applied->Valid());

    // A saved volume outside 0..1 rejects the whole file like an out-of-range zoom, and the file is left alone.
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    for (float BadVolume : { 1.5f, -.01f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
    {
        Values->MasterVolume = BadVolume;
        const auto BadVolumeFile = FixtureBytes(*Values);
        const auto BadVolumeLoad = Fixture.WriteLoad(BadVolumeFile);
        TestTrue(TEXT("An invalid saved volume makes the file Corrupt, without settings or recovery data"),
            BadVolumeLoad.Status == ELDLocalSettingsLoadStatus::Corrupt && !BadVolumeLoad.Settings && !BadVolumeLoad.RecoverablePreferences
            && BadVolumeLoad.Message.Contains(TEXT("主音量")));
        TestTrue(TEXT("Rejecting a saved volume leaves the file byte-identical"), OnDisk(BadVolumeFile));
    }

    // Schema 6 has the name but no volume: an explicit migration keeps what it stored and uses the default volume.
    Values->Bindings[TEXT("Skill1")] = EKeys::F6;
    Values->Zoom = 1550;
    // Never written by the schema 6 layout; the migration must not pick it up from anywhere.
    Values->MasterVolume = .2f;
    const auto VolumelessFile = FixtureBytes(*Values, VolumelessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(VolumelessFile);
    TestTrue(TEXT("A schema 6 file is an explicit successful migration, never plain Loaded"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && !Migrated.RecoverablePreferences);
    TestTrue(TEXT("The migration keeps the name, bindings and camera preferences and uses the full default volume"), Migrated.Settings
        && Migrated.Settings->MasterVolume == 1.f && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Migrated.Settings->Zoom == 1550 && !Migrated.Settings->bEdgePan
        && Migrated.Settings->Valid());
    TestTrue(TEXT("Migrated values are applied and dirty, not persistence verified or recovery gated"),
        Migrated.Settings && Migrated.Settings->IsDirty() && !Migrated.Settings->NeedsRecovery());
    TestTrue(TEXT("The schema 6 migration message names the default volume"),
        Migrated.Message.Contains(TEXT("迁移")) && Migrated.Message.Contains(TEXT("主音量使用默认值 100%")));
    TestTrue(TEXT("Loading never rewrites the schema 6 file"), OnDisk(VolumelessFile));
    TestTrue(TEXT("The next verified save writes the migrated values"), Migrated.Settings && Migrated.Settings->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("The rewritten file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Upgraded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The rewritten file loads as current with the kept name and the default volume"),
        Upgraded.Status == ELDLocalSettingsLoadStatus::Loaded && Upgraded.Settings && Upgraded.Settings->MasterVolume == 1.f
        && Upgraded.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Upgraded.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Upgraded.Settings->Zoom == 1550);
    Values->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto VolumelessRejected = Fixture.WriteLoad(FixtureBytes(*Values, VolumelessFixtureSchema, 0));
    TestTrue(TEXT("A schema 6 file with a retired action keeps the rejection and recovery path, with the default volume"),
        VolumelessRejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !VolumelessRejected.Settings && VolumelessRejected.RecoverablePreferences
        && VolumelessRejected.RecoverablePreferences->MasterVolume == 1.f && VolumelessRejected.Message.Contains(TEXT("Development"))
        && VolumelessRejected.RecoverablePreferences->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));
    Values->Bindings.Remove(TEXT("Development"));
    auto DamagedVolumeless = VolumelessFile;
    DamagedVolumeless.Last() ^= 1;
    Fixture.Write(DamagedVolumeless);
    TestTrue(TEXT("A damaged schema 6 file is Corrupt"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);

    // Schema 5 (no name, no volume) still migrates explicitly.
    const auto NamelessFile = FixtureBytes(*Values, NamelessFixtureSchema, 0);
    const auto Nameless = Fixture.WriteLoad(NamelessFile);
    TestTrue(TEXT("A schema 5 file still migrates with the default volume and an unset name"),
        Nameless.Status == ELDLocalSettingsLoadStatus::Migrated && Nameless.Settings && Nameless.Settings->MasterVolume == 1.f
        && Nameless.Settings->PlayerName.IsEmpty() && Nameless.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Nameless.Settings->IsDirty());
    TestTrue(TEXT("The schema 5 migration message names the default volume and still asks for a name"),
        Nameless.Message.Contains(TEXT("主音量使用默认值 100%")) && Nameless.Message.Contains(TEXT("名称")));
    TestTrue(TEXT("Loading never rewrites the schema 5 file"), OnDisk(NamelessFile));

    // The game instance applies a slider value to the live owner at once and leaves the write to its debounced flush.
    auto* Instance = NewObject<ULDGameInstance>();
    TestNull(TEXT("A game instance that never ran Init has no audio subsystem"), Instance->GetSubsystem<ULDAudioSubsystem>());
    auto* Session = Instance->UseIsolatedLocalSettings(Fixture.Id);
    if (!TestNotNull(TEXT("The isolated fixture supplies the applied settings"), Session)) { return false; }
    TestTrue(TEXT("The migrated values flush as the current schema and leave the owner clean"), Instance->FlushLocalSettings().IsSaved() && !Session->IsDirty());
    TArray<uint8> Verified;
    TestTrue(TEXT("Read the verified bytes"), FFileHelper::LoadFileToArray(Verified, *Fixture.Storage.Filename()));
    const auto Changed = Instance->SetAppliedBusVolume(ELDAudioBus::Master, .6f);
    TestTrue(TEXT("Without an audio subsystem the volume still applies to the live owner and marks it unsaved"),
        Changed.Status == ELDLocalSettingsSaveStatus::NoChanges && Changed.Message.IsEmpty()
        && Session->MasterVolume == .6f && Session->IsDirty());
    TestEqual(TEXT("The game instance reports the volume message"), Instance->GetLocalSettingsMessage(), Changed.Message);
    TestTrue(TEXT("A slider value waits for the debounced flush instead of writing the file"),
        Instance->IsLocalSettingsFlushPending() && OnDisk(Verified));
    const auto Refused = Instance->SetAppliedBusVolume(ELDAudioBus::Master, std::numeric_limits<float>::quiet_NaN());
    TestTrue(TEXT("A non-finite volume is refused explicitly and keeps the applied value"),
        Refused.Status == ELDLocalSettingsSaveStatus::Invalid && !Refused.Message.IsEmpty() && Session->MasterVolume == .6f);
    TestTrue(TEXT("The flush writes the applied volume"), Instance->FlushLocalSettings().IsSaved() && !Session->IsDirty());
    const auto Flushed = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Restart restores the flushed volume"),
        Flushed.Status == ELDLocalSettingsLoadStatus::Loaded && Flushed.Settings && Flushed.Settings->MasterVolume == .6f);
    auto* ResetDraft = Session->CreateDraft();
    ResetDraft->ResetLocalDefaults();
    TestTrue(TEXT("Restoring defaults through the game instance applies and saves the default volume"),
        Instance->ApplyLocalSettings(*ResetDraft).IsSaved() && Session->MasterVolume == 1.f);

    // Recovery data from a rejected file carries its validated volume into the session; the gated file stays unchanged.
    Values->MasterVolume = .4f;
    Values->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto RejectedFile = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    Fixture.Write(RejectedFile);
    auto* RecoveryInstance = NewObject<ULDGameInstance>();
    auto* Recovered = RecoveryInstance->UseIsolatedLocalSettings(Fixture.Id);
    if (!TestNotNull(TEXT("The rejected fixture still supplies session settings"), Recovered)) { return false; }
    TestTrue(TEXT("Recovery keeps the validated volume for the session and requires explicit replacement"),
        Recovered->MasterVolume == .4f && Recovered->NeedsRecovery());
    const auto Gated = RecoveryInstance->SetAppliedBusVolume(ELDAudioBus::Master, .5f);
    TestTrue(TEXT("A recovery-gated volume change applies without promising an automatic save"),
        Gated.Status == ELDLocalSettingsSaveStatus::NoChanges && Recovered->MasterVolume == .5f && !Gated.Message.Contains(TEXT("稍后自动保存")));
    TestTrue(TEXT("The gated flush keeps the rejected file byte-identical"),
        RecoveryInstance->FlushLocalSettings().Status == ELDLocalSettingsSaveStatus::RecoveryRequired && OnDisk(RejectedFile));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsCameraPanSpeedTest, "Lockdown.Rules.LocalSettingsCameraPanSpeed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsCameraPanSpeedTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit camera pan fixture"));
    auto OnDisk = [&](const TArray<uint8>& Expected) { TArray<uint8> Actual; return FFileHelper::LoadFileToArray(Actual, *Fixture.Storage.Filename()) && Actual == Expected; };
    // The coordinator's default; the domain belongs to the UI settings module, not to the content catalog.
    const float DefaultPan = 1800;
    uint32 SavedSchema = 0;
    FString Error;

    // The current schema stores the camera-only pan speed: save, then restore it exactly.
    TestTrue(TEXT("The camera pan domain is 900..3600 cm/s"),
        ULDControlSettings::MinCameraPanCmPerSec == 900.f && ULDControlSettings::MaxCameraPanCmPerSec == 3600.f);
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestTrue(TEXT("The default camera pan speed is 1800 cm/s"),
        Applied->GetCameraPanCmPerSec() == DefaultPan && GetDefault<ULDControlSettings>()->CameraPanCmPerSec == DefaultPan);
    TestTrue(TEXT("The applied owner accepts a legal pan speed and marks it unsaved"),
        Applied->SetAppliedCameraPanSpeed(2700, Error) && Error.IsEmpty() && Applied->IsDirty() && Applied->GetCameraPanCmPerSec() == 2700.f);
    TestTrue(TEXT("The pan speed is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("The verified file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores the exact pan speed as persistence verified"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->GetCameraPanCmPerSec() == 2700.f
        && Loaded.Settings->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    for (float Bound : { ULDControlSettings::MinCameraPanCmPerSec, ULDControlSettings::MaxCameraPanCmPerSec })
    {
        TestTrue(TEXT("Both domain bounds are legal pan speeds"), Applied->SetAppliedCameraPanSpeed(Bound, Error) && Applied->GetCameraPanCmPerSec() == Bound);
        TestTrue(TEXT("A domain bound is saved and verified"), Applied->SaveLocalSettings().IsSaved());
        const auto BoundLoad = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
        TestTrue(TEXT("A domain bound reloads exactly"),
            BoundLoad.Status == ELDLocalSettingsLoadStatus::Loaded && BoundLoad.Settings && BoundLoad.Settings->GetCameraPanCmPerSec() == Bound);
    }

    // Only finite values inside the domain reach the applied owner; a draft never takes one.
    auto* Draft = Applied->CreateDraft();
    TestFalse(TEXT("A draft cannot set the applied pan speed"), Draft->SetAppliedCameraPanSpeed(1200, Error));
    TestTrue(TEXT("A refused draft pan speed is explained and leaves the draft unchanged"), !Error.IsEmpty() && Draft->CameraPanCmPerSec == 3600.f);
    for (float Invalid : { 899.f, 3601.f, 0.f, -1800.f, std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity() })
    {
        TestFalse(TEXT("A non-finite or out-of-domain pan speed is refused"), Applied->SetAppliedCameraPanSpeed(Invalid, Error));
        TestTrue(TEXT("A refused pan speed is explained and keeps the applied value"), !Error.IsEmpty() && Applied->CameraPanCmPerSec == 3600.f);
    }
    TestTrue(TEXT("Refused pan speeds never mark the verified owner dirty"), Applied->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    for (float Invalid : { std::numeric_limits<float>::quiet_NaN(), 3900.f })
    {
        Draft->CameraPanCmPerSec = Invalid;
        TestFalse(TEXT("Apply refuses a draft carrying a non-finite or out-of-domain pan speed"), Applied->ApplyLocalSettings(*Draft, Error));
        TestTrue(TEXT("The refusal names the pan speed and keeps the verified applied value"), Error.Contains(TEXT("镜头平移速度"))
            && Applied->CameraPanCmPerSec == 3600.f && Applied->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    }

    // Restoring local defaults covers the pan speed but never the player name.
    TestTrue(TEXT("Prepare a chosen name"), Applied->SetAppliedPlayerName(TEXT("王小明"), Error));
    Applied->ResetLocalDefaults();
    TestTrue(TEXT("Restoring local defaults returns the pan speed to 1800 cm/s and keeps the player name"),
        Applied->GetCameraPanCmPerSec() == DefaultPan && Applied->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive) && Applied->Valid());

    // A saved pan speed outside the domain rejects the whole file like an out-of-range zoom or volume; the file is left alone.
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    for (float BadPan : { 899.f, 3601.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
    {
        Values->CameraPanCmPerSec = BadPan;
        const auto BadPanFile = FixtureBytes(*Values);
        const auto BadPanLoad = Fixture.WriteLoad(BadPanFile);
        TestTrue(TEXT("An invalid saved pan speed makes the file Corrupt, without settings or recovery data"),
            BadPanLoad.Status == ELDLocalSettingsLoadStatus::Corrupt && !BadPanLoad.Settings && !BadPanLoad.RecoverablePreferences
            && BadPanLoad.Message.Contains(TEXT("镜头平移速度")));
        TestTrue(TEXT("Rejecting a saved pan speed leaves the file byte-identical"), OnDisk(BadPanFile));
    }

    // Schema 7 has the volume but no pan speed: an explicit migration keeps everything it stored and uses the default.
    Values->Bindings[TEXT("Skill1")] = EKeys::F6;
    Values->Zoom = 1550;
    Values->MasterVolume = .4f;
    // Never written by the schema 7 layout; the migration must not pick it up from anywhere.
    Values->CameraPanCmPerSec = 3000;
    const auto PanlessFile = FixtureBytes(*Values, PanlessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(PanlessFile);
    TestTrue(TEXT("A schema 7 file is an explicit successful migration, never plain Loaded"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && !Migrated.RecoverablePreferences);
    TestTrue(TEXT("The migration keeps the name, volume, bindings and camera preferences and uses the default pan speed"), Migrated.Settings
        && Migrated.Settings->GetCameraPanCmPerSec() == DefaultPan && Migrated.Settings->MasterVolume == .4f
        && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Migrated.Settings->Zoom == 1550 && !Migrated.Settings->bEdgePan
        && Migrated.Settings->Valid());
    TestTrue(TEXT("Migrated values are applied and dirty, not persistence verified or recovery gated"), Migrated.Settings
        && Migrated.Settings->GetPhase() == ELDLocalSettingsPhase::ConfirmedApplied && !Migrated.Settings->NeedsRecovery());
    TestTrue(TEXT("The schema 7 migration message names the default pan speed"),
        Migrated.Message.Contains(TEXT("迁移")) && Migrated.Message.Contains(TEXT("镜头平移速度使用默认值 18 米/秒")));
    TestTrue(TEXT("Loading never rewrites the schema 7 file"), OnDisk(PanlessFile));
    TestTrue(TEXT("The next verified save writes the migrated values"), Migrated.Settings && Migrated.Settings->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("The rewritten file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Upgraded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The rewritten file loads as current with the kept values and the default pan speed"),
        Upgraded.Status == ELDLocalSettingsLoadStatus::Loaded && Upgraded.Settings && Upgraded.Settings->GetCameraPanCmPerSec() == DefaultPan
        && Upgraded.Settings->MasterVolume == .4f && Upgraded.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Upgraded.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Upgraded.Settings->Zoom == 1550);
    Values->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto PanlessRejected = Fixture.WriteLoad(FixtureBytes(*Values, PanlessFixtureSchema, 0));
    TestTrue(TEXT("A schema 7 file with a retired action keeps the rejection and recovery path, with the default pan speed"),
        PanlessRejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !PanlessRejected.Settings && PanlessRejected.RecoverablePreferences
        && PanlessRejected.RecoverablePreferences->GetCameraPanCmPerSec() == DefaultPan
        && PanlessRejected.RecoverablePreferences->MasterVolume == .4f && PanlessRejected.Message.Contains(TEXT("Development")));
    Values->Bindings.Remove(TEXT("Development"));
    auto DamagedPanless = PanlessFile;
    DamagedPanless.Last() ^= 1;
    Fixture.Write(DamagedPanless);
    TestTrue(TEXT("A damaged schema 7 file is Corrupt"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);

    // Schemas 5 and 6 still migrate explicitly, with the default pan speed as well as the default volume.
    for (const uint32 Older : { NamelessFixtureSchema, VolumelessFixtureSchema })
    {
        const auto OlderFile = FixtureBytes(*Values, Older, 0);
        const auto OlderLoad = Fixture.WriteLoad(OlderFile);
        TestTrue(TEXT("An older schema still migrates with the default pan speed and the default volume"),
            OlderLoad.Status == ELDLocalSettingsLoadStatus::Migrated && OlderLoad.Settings && OlderLoad.Settings->GetCameraPanCmPerSec() == DefaultPan
            && OlderLoad.Settings->MasterVolume == 1.f && OlderLoad.Settings->Key(TEXT("Skill1")) == EKeys::F6 && OlderLoad.Settings->IsDirty());
        TestTrue(TEXT("The older migration message names the default pan speed"),
            OlderLoad.Message.Contains(TEXT("迁移")) && OlderLoad.Message.Contains(TEXT("镜头平移速度使用默认值 18 米/秒")));
        TestTrue(TEXT("Loading never rewrites an older file"), OnDisk(OlderFile));
    }

    // Recovery data from a rejected current file carries its validated pan speed into the session; the gated file stays unchanged.
    Values->CameraPanCmPerSec = 2400;
    Values->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto RejectedFile = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    Fixture.Write(RejectedFile);
    auto* RecoveryInstance = NewObject<ULDGameInstance>();
    auto* Recovered = RecoveryInstance->UseIsolatedLocalSettings(Fixture.Id);
    if (!TestNotNull(TEXT("The rejected fixture still supplies session settings"), Recovered)) { return false; }
    TestTrue(TEXT("Recovery keeps the validated pan speed for the session and requires explicit replacement"),
        Recovered->GetCameraPanCmPerSec() == 2400.f && Recovered->NeedsRecovery());
    TestTrue(TEXT("The gated flush keeps the rejected file byte-identical"),
        RecoveryInstance->FlushLocalSettings().Status == ELDLocalSettingsSaveStatus::RecoveryRequired && OnDisk(RejectedFile));
    TestTrue(TEXT("Confirmed recovery writes the kept pan speed in the current schema"), RecoveryInstance->ConfirmLocalSettingsRecovery().IsSaved());
    const auto Replaced = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The replacement restores the kept pan speed"),
        Replaced.Status == ELDLocalSettingsLoadStatus::Loaded && Replaced.Settings && Replaced.Settings->GetCameraPanCmPerSec() == 2400.f);
    auto* ResetDraft = Recovered->CreateDraft();
    ResetDraft->ResetLocalDefaults();
    TestTrue(TEXT("Restoring defaults through the game instance applies and saves the default pan speed"),
        RecoveryInstance->ApplyLocalSettings(*ResetDraft).IsSaved() && Recovered->GetCameraPanCmPerSec() == DefaultPan);
    const auto Restored = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Restart restores the default pan speed and keeps the player name"),
        Restored.Status == ELDLocalSettingsLoadStatus::Loaded && Restored.Settings && Restored.Settings->GetCameraPanCmPerSec() == DefaultPan
        && Restored.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsMinimapOrientationTest, "Lockdown.Rules.LocalSettingsMinimapOrientation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsMinimapOrientationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit minimap orientation fixture"));
    auto OnDisk = [&](const TArray<uint8>& Expected) { TArray<uint8> Actual; return FFileHelper::LoadFileToArray(Actual, *Fixture.Storage.Filename()) && Actual == Expected; };
    const ELDMinimapOrientation Camera = ELDMinimapOrientation::Camera, Facing = ELDMinimapOrientation::Facing, North = ELDMinimapOrientation::North;
    uint32 SavedSchema = 0;
    FString Error;

    // Schema 9 added the minimap orientation; 跟随镜头 is the user's default.
    TestTrue(TEXT("Every orientation has its player-facing name and no other value has one"),
        ULDControlSettings::MinimapOrientationLabel(Camera).Equals(TEXT("跟随镜头"), ESearchCase::CaseSensitive)
        && ULDControlSettings::MinimapOrientationLabel(Facing).Equals(TEXT("跟随角色朝向"), ESearchCase::CaseSensitive)
        && ULDControlSettings::MinimapOrientationLabel(North).Equals(TEXT("固定正北"), ESearchCase::CaseSensitive)
        && ULDControlSettings::MinimapOrientationLabel(static_cast<ELDMinimapOrientation>(3)).IsEmpty());
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestTrue(TEXT("The default minimap orientation follows the camera"),
        Applied->GetMinimapOrientation() == Camera && GetDefault<ULDControlSettings>()->MinimapOrientation == Camera);
    for (const ELDMinimapOrientation Value : { Facing, North, Camera })
    {
        TestTrue(TEXT("The applied owner accepts every orientation and marks it unsaved"),
            Applied->SetAppliedMinimapOrientation(Value, Error) && Error.IsEmpty() && Applied->IsDirty() && Applied->GetMinimapOrientation() == Value);
        TestTrue(TEXT("The orientation is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
        TestTrue(TEXT("The verified file declares the current schema"), FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
        const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
        TestTrue(TEXT("A current-schema round trip restores the exact orientation as persistence verified"),
            Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->GetMinimapOrientation() == Value
            && Loaded.Settings->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    }

    // Only the three orientations reach the applied owner; a draft never takes one.
    TestTrue(TEXT("Prepare a verified 固定正北"), Applied->SetAppliedMinimapOrientation(North, Error) && Applied->SaveLocalSettings().IsSaved());
    auto* Draft = Applied->CreateDraft();
    TestFalse(TEXT("A draft cannot set the applied orientation"), Draft->SetAppliedMinimapOrientation(Facing, Error));
    TestTrue(TEXT("A refused draft orientation is explained and leaves the draft unchanged"), !Error.IsEmpty() && Draft->MinimapOrientation == North);
    for (const uint8 Invalid : { uint8(3), uint8(255) })
    {
        TestFalse(TEXT("An unknown orientation is refused"), Applied->SetAppliedMinimapOrientation(static_cast<ELDMinimapOrientation>(Invalid), Error));
        TestTrue(TEXT("A refused orientation is explained and keeps the applied value"), !Error.IsEmpty() && Applied->MinimapOrientation == North);
        Draft->MinimapOrientation = static_cast<ELDMinimapOrientation>(Invalid);
        TestFalse(TEXT("Apply refuses a draft carrying an unknown orientation"), Applied->ApplyLocalSettings(*Draft, Error));
        TestTrue(TEXT("The refusal names the minimap orientation and keeps the verified applied value"), Error.Contains(TEXT("小地图朝向"))
            && Applied->MinimapOrientation == North && Applied->GetPhase() == ELDLocalSettingsPhase::PersistenceVerified);
    }

    // Restoring local defaults returns to 跟随镜头 but never clears the player name.
    TestTrue(TEXT("Prepare a chosen name"), Applied->SetAppliedPlayerName(TEXT("王小明"), Error));
    Applied->ResetLocalDefaults();
    TestTrue(TEXT("Restoring local defaults returns the orientation to Camera and keeps the player name"),
        Applied->GetMinimapOrientation() == Camera && Applied->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive) && Applied->Valid());

    // A stored orientation outside the enumeration rejects the whole file like an out-of-range zoom; the file is left alone.
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    for (const uint8 Invalid : { uint8(3), uint8(255) })
    {
        Values->MinimapOrientation = static_cast<ELDMinimapOrientation>(Invalid);
        const auto BadFile = FixtureBytes(*Values);
        const auto BadLoad = Fixture.WriteLoad(BadFile);
        TestTrue(TEXT("An invalid saved orientation makes the file Corrupt, without settings or recovery data"),
            BadLoad.Status == ELDLocalSettingsLoadStatus::Corrupt && !BadLoad.Settings && !BadLoad.RecoverablePreferences
            && BadLoad.Message.Contains(TEXT("小地图朝向")));
        TestTrue(TEXT("Rejecting a saved orientation leaves the file byte-identical"), OnDisk(BadFile));
    }

    // Schema 8 has the pan speed but no orientation: an explicit migration keeps everything it stored and uses 跟随镜头.
    Values->Bindings[TEXT("Skill1")] = EKeys::F6;
    Values->Zoom = 1550;
    Values->MasterVolume = .4f;
    Values->CameraPanCmPerSec = 2700;
    // Never written by the schema 8 layout; the migration must not pick it up from anywhere.
    Values->MinimapOrientation = North;
    const auto OrientationlessFile = FixtureBytes(*Values, OrientationlessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(OrientationlessFile);
    TestTrue(TEXT("A schema 8 file is an explicit successful migration, never plain Loaded"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && !Migrated.RecoverablePreferences);
    TestTrue(TEXT("The migration keeps the name, volume, pan speed, bindings and camera preferences and uses Camera"), Migrated.Settings
        && Migrated.Settings->GetMinimapOrientation() == Camera && Migrated.Settings->GetCameraPanCmPerSec() == 2700.f
        && Migrated.Settings->MasterVolume == .4f && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Migrated.Settings->Zoom == 1550 && !Migrated.Settings->bEdgePan
        && Migrated.Settings->Valid());
    TestTrue(TEXT("Migrated values are applied and dirty, not persistence verified or recovery gated"), Migrated.Settings
        && Migrated.Settings->GetPhase() == ELDLocalSettingsPhase::ConfirmedApplied && !Migrated.Settings->NeedsRecovery());
    TestTrue(TEXT("The schema 8 migration message names the default orientation"),
        Migrated.Message.Contains(TEXT("迁移")) && Migrated.Message.Contains(TEXT("小地图朝向使用默认值“跟随镜头”")));
    TestTrue(TEXT("Loading never rewrites the schema 8 file"), OnDisk(OrientationlessFile));
    TestTrue(TEXT("The next verified save writes the migrated values"), Migrated.Settings && Migrated.Settings->SaveLocalSettings().IsSaved());
    TestTrue(TEXT("The rewritten file declares the current schema"), FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Upgraded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The rewritten file loads as current with the kept values and Camera"),
        Upgraded.Status == ELDLocalSettingsLoadStatus::Loaded && Upgraded.Settings && Upgraded.Settings->GetMinimapOrientation() == Camera
        && Upgraded.Settings->GetCameraPanCmPerSec() == 2700.f && Upgraded.Settings->Key(TEXT("Skill1")) == EKeys::F6);
    Values->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto OrientationlessRejected = Fixture.WriteLoad(FixtureBytes(*Values, OrientationlessFixtureSchema, 0));
    TestTrue(TEXT("A schema 8 file with a retired action keeps the rejection and recovery path, with Camera"),
        OrientationlessRejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !OrientationlessRejected.Settings
        && OrientationlessRejected.RecoverablePreferences && OrientationlessRejected.RecoverablePreferences->GetMinimapOrientation() == Camera
        && OrientationlessRejected.RecoverablePreferences->GetCameraPanCmPerSec() == 2700.f
        && OrientationlessRejected.Message.Contains(TEXT("Development")));
    Values->Bindings.Remove(TEXT("Development"));
    auto DamagedOrientationless = OrientationlessFile;
    DamagedOrientationless.Last() ^= 1;
    Fixture.Write(DamagedOrientationless);
    TestTrue(TEXT("A damaged schema 8 file is Corrupt"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);

    // Schemas 5, 6 and 7 still migrate explicitly, with Camera as well as their older defaults.
    for (const uint32 Older : { NamelessFixtureSchema, VolumelessFixtureSchema, PanlessFixtureSchema })
    {
        const auto OlderFile = FixtureBytes(*Values, Older, 0);
        const auto OlderLoad = Fixture.WriteLoad(OlderFile);
        TestTrue(TEXT("An older schema still migrates with Camera and the default pan speed"),
            OlderLoad.Status == ELDLocalSettingsLoadStatus::Migrated && OlderLoad.Settings && OlderLoad.Settings->GetMinimapOrientation() == Camera
            && OlderLoad.Settings->GetCameraPanCmPerSec() == 1800.f && OlderLoad.Settings->Key(TEXT("Skill1")) == EKeys::F6 && OlderLoad.Settings->IsDirty());
        TestTrue(TEXT("The older migration message names the default orientation"),
            OlderLoad.Message.Contains(TEXT("迁移")) && OlderLoad.Message.Contains(TEXT("小地图朝向使用默认值“跟随镜头”")));
        TestTrue(TEXT("Loading never rewrites an older file"), OnDisk(OlderFile));
    }

    // Recovery data from a rejected current file carries its validated orientation into the session; the gated file stays unchanged.
    Values->MinimapOrientation = Facing;
    Values->Bindings.Add(TEXT("Development"), EKeys::F9);
    const auto RejectedFile = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    Fixture.Write(RejectedFile);
    auto* RecoveryInstance = NewObject<ULDGameInstance>();
    auto* Recovered = RecoveryInstance->UseIsolatedLocalSettings(Fixture.Id);
    if (!TestNotNull(TEXT("The rejected fixture still supplies session settings"), Recovered)) { return false; }
    TestTrue(TEXT("Recovery keeps the validated orientation for the session and requires explicit replacement"),
        Recovered->GetMinimapOrientation() == Facing && Recovered->NeedsRecovery());
    TestTrue(TEXT("The gated flush keeps the rejected file byte-identical"),
        RecoveryInstance->FlushLocalSettings().Status == ELDLocalSettingsSaveStatus::RecoveryRequired && OnDisk(RejectedFile));
    TestTrue(TEXT("Confirmed recovery writes the kept orientation in the current schema"), RecoveryInstance->ConfirmLocalSettingsRecovery().IsSaved());
    const auto Replaced = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The replacement restores the kept orientation"),
        Replaced.Status == ELDLocalSettingsLoadStatus::Loaded && Replaced.Settings && Replaced.Settings->GetMinimapOrientation() == Facing);
    auto* ResetDraft = Recovered->CreateDraft();
    ResetDraft->ResetLocalDefaults();
    TestTrue(TEXT("Restoring defaults through the game instance applies and saves Camera"),
        RecoveryInstance->ApplyLocalSettings(*ResetDraft).IsSaved() && Recovered->GetMinimapOrientation() == Camera);
    const auto Restored = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Restart restores Camera and keeps the player name"),
        Restored.Status == ELDLocalSettingsLoadStatus::Loaded && Restored.Settings && Restored.Settings->GetMinimapOrientation() == Camera
        && Restored.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalControlRegistryTest, "Lockdown.Rules.LocalControlRegistryIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalControlRegistryTest::RunTest(const FString& Parameters)
{
    const TCHAR* const Expected[] = { TEXT("Select"), TEXT("Navigate"), TEXT("AttackMove"), TEXT("Skill1"), TEXT("Skill2"),
        TEXT("SkillE"), TEXT("Dash"), TEXT("Stop"), TEXT("Details"), TEXT("Workshop"), TEXT("Scoreboard"), TEXT("BigMap"), TEXT("Mark"), TEXT("PanUp"), TEXT("PanDown"), TEXT("PanLeft"),
        TEXT("PanRight"), TEXT("Recenter"), TEXT("Follow"), TEXT("Zoom"), TEXT("Back"), TEXT("Pick1"), TEXT("Pick2"), TEXT("Pick3"),
        TEXT("QuickPick1"), TEXT("QuickPick2"), TEXT("QuickPick3"), TEXT("Spawn1"), TEXT("Spawn2"), TEXT("Spawn3"), TEXT("Spawn4"), TEXT("Spawn5") };
    const auto& Registry = ULDControlSettings::Definitions();
    if (!TestEqual(TEXT("One Demo registry holds exactly the Spec action set"), Registry.Num(), int32(UE_ARRAY_COUNT(Expected)))) { return false; }
    TSet<TPair<uint8, FKey>> DefaultKeys;
    for (int32 Index = 0; Index < Registry.Num(); ++Index)
    {
        const auto& Binding = Registry[Index];
        const TPair<uint8, FKey> Press(uint8(Binding.Chord), Binding.Key);
        TestTrue(TEXT("Registry order and action names are fixed"), Binding.Action == FName(Expected[Index]));
        TestFalse(TEXT("Every action has a visible label"), Binding.Label.IsEmpty());
        TestFalse(TEXT("Default keys never collide within a chord"), DefaultKeys.Contains(Press));
        TestTrue(TEXT("Only Zoom is an axis"), Binding.Axis == (Binding.Action == TEXT("Zoom")));
        DefaultKeys.Add(Press);
    }
    auto* Settings = ULDControlSettings::CreateSessionSettings(FLDLocalSettingsStorage::Automation(FGuid::NewGuid()));
    TestTrue(TEXT("Default registry is complete and conflict free"), Settings->Valid());
    TestEqual(TEXT("Left mouse binding uses its Chinese display name"),Settings->Label(TEXT("Select")),FString(TEXT("鼠标左键")));
    TestEqual(TEXT("Right mouse binding uses its Chinese display name"),Settings->Label(TEXT("Navigate")),FString(TEXT("鼠标右键")));
    TestTrue(TEXT("Spec defaults: Q/W/E abilities, D dash, A attack-move, C stat ring, S stop, Esc back"),
        Settings->Key(TEXT("Skill1")) == EKeys::Q && Settings->Key(TEXT("Skill2")) == EKeys::W
        && Settings->Key(TEXT("SkillE")) == EKeys::E
        && Settings->Key(TEXT("Dash")) == EKeys::D
        && Settings->Key(TEXT("AttackMove")) == EKeys::A
        && Settings->Key(TEXT("Details")) == EKeys::C && Settings->Key(TEXT("Workshop")) == EKeys::B
        && Settings->Key(TEXT("Stop")) == EKeys::S && Settings->Key(TEXT("Back")) == EKeys::Escape
        && Settings->Key(TEXT("Scoreboard")) == EKeys::Tab);
    FString Error;
    for (const TCHAR* Name : RetiredActions)
    {
        TestFalse(TEXT("Default bindings never contain a retired action"), Settings->Bindings.Contains(Name));
        TestFalse(TEXT("Retired action cannot be rebound"), Settings->Rebind(Name, EKeys::F9, Error));
        Settings->Bindings.Add(Name, EKeys::F9);
        TestFalse(TEXT("A retired name injected into the raw map still resolves to no key"), Settings->Key(Name).IsValid());
        TestFalse(TEXT("A raw map carrying a retired name is invalid"), Settings->Valid());
        Settings->Bindings.Remove(Name);
    }
    TestTrue(TEXT("Raw-map probes leave exactly the Demo defaults"), HasExactDemoDefaults(*Settings));
    FString Swapped;
    TestTrue(TEXT("Conflicting action key swaps bindings cleanly (#331)"),
        Settings->Rebind(TEXT("PanUp"), EKeys::Q, Error, &Swapped)
        && Settings->Key(TEXT("PanUp")) == EKeys::Q && Settings->Key(TEXT("Skill1")) == EKeys::Up && !Swapped.IsEmpty());
    Settings->ResetBindings();
    const auto Before = Settings->Bindings;
    TestFalse(TEXT("Reserved Back key cannot be swapped onto another action"), Settings->Rebind(TEXT("PanUp"), EKeys::Escape, Error));
    TestTrue(TEXT("Rejected rebind preserves every binding"), Settings->Bindings.OrderIndependentCompareEqual(Before));
    TestTrue(TEXT("The applied owner accepts a chosen name"), Settings->SetAppliedPlayerName(TEXT("王小明"), Error));
    Settings->TextScale = 1.25f;
    Settings->Zoom = 1600;
    Settings->MinimapOrientation = ELDMinimapOrientation::North;
    Settings->ResetBindings();
    TestTrue(TEXT("Resetting bindings preserves unrelated preferences and the name"), Settings->TextScale == 1.25f && Settings->Zoom == 1600
        && Settings->MinimapOrientation == ELDMinimapOrientation::North && Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive));
    Settings->ResetLocalDefaults();
    const auto* Defaults = GetDefault<ULDControlSettings>();
    TestTrue(TEXT("Restoring local defaults resets keys, camera, text and the minimap orientation but never deletes the player name"),
        Settings->TextScale == Defaults->TextScale && Settings->Zoom == Defaults->Zoom && HasExactDemoDefaults(*Settings)
        && Settings->MinimapOrientation == Defaults->MinimapOrientation
        && Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive) && Settings->Valid());
    auto* Draft = Settings->CreateDraft();
    Draft->Bindings.Add(TEXT("Sprint"), EKeys::LeftShift);
    TestFalse(TEXT("A draft carrying a retired action cannot be applied"), Settings->ApplyLocalSettings(*Draft, Error));
    TestTrue(TEXT("The rejection names the retired action"), Error.Contains(TEXT("Sprint")));
    TestFalse(TEXT("Rejected apply leaves the owner unchanged"), Settings->Bindings.Contains(TEXT("Sprint")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsTravelFlushTest, "Lockdown.Rules.LocalSettingsTravelFlush",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsTravelFlushTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto* Instance = NewObject<ULDGameInstance>();
    auto* Applied = Instance->UseIsolatedLocalSettings(Fixture.Id);
    FString Error;
    TestTrue(TEXT("A legal applied zoom is accepted"), Applied->SetAppliedZoom(1650, Error));
    Applied->SetAppliedFollowing(false);
    auto* LocalDraft = Applied->CreateDraft();
    LocalDraft->Zoom = 1300;
    Instance->RequestLocalSettingsFlush();
    Instance->PrepareLocalSettingsForTravel();
    const auto Restarted = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Travel flushes latest applied zoom/follow without waiting for a world or widget timer"),
        Restarted.Status == ELDLocalSettingsLoadStatus::Loaded && Restarted.Settings
        && Restarted.Settings->Zoom == 1650 && !Restarted.Settings->bStartFollowing);
    TestTrue(TEXT("An uncommitted draft remains unsavable after travel"),
        LocalDraft->SaveLocalSettings().Status == ELDLocalSettingsSaveStatus::Invalid);
    auto Draft = DisplayFixture();
    Draft.bVSync = true;
    TestTrue(TEXT("Isolated automation never applies or saves real display settings"),
        Instance->ApplyDisplaySettings(Draft).Status == ELDDisplaySettingsStatus::Unavailable
        && !Instance->AreDisplaySettingsDirty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalDisplayBorderlessOnlyTest, "Lockdown.Rules.LocalDisplayBorderlessOnly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalDisplayBorderlessOnlyTest::RunTest(const FString& Parameters)
{
    // Issue #98. A detached owner holding an older windowed save; no real viewport or window is touched.
    auto* Settings = NewObject<UGameUserSettings>();
    Settings->SetScreenResolution(FIntPoint(1280, 720));
    Settings->SetFullscreenMode(EWindowMode::Windowed);
    Settings->ConfirmVideoMode();
    Settings->SetVSyncEnabled(true);
    Settings->ScalabilityQuality.SetFromSingleQualityLevel(0);
    Settings->ScalabilityQuality.ResolutionQuality = 50.f;
    const auto Before = FLDDisplaySettings::Read(*Settings);
    const FIntPoint Desktop = Settings->GetDesktopResolution();
    if (!TestTrue(TEXT("The desktop resolution is known"), Desktop.X > 0 && Desktop.Y > 0)) { return false; }
    LDLocalSettings::HoldBorderlessDesktop(*Settings);
    TestTrue(TEXT("An older windowed save becomes borderless"), Settings->GetFullscreenMode() == EWindowMode::WindowedFullscreen);
    TestTrue(TEXT("The window uses the desktop resolution"), Settings->GetScreenResolution() == Desktop);
    TestTrue(TEXT("It is the confirmed mode, so a later save writes no unconfirmed window"),
        Settings->GetLastConfirmedFullscreenMode() == EWindowMode::WindowedFullscreen
        && Settings->GetLastConfirmedScreenResolution() == Desktop);
    const auto Held = FLDDisplaySettings::Read(*Settings);
    TestTrue(TEXT("VSync, quality and render scale are untouched while mode & resolution update (#331)"),
        Held.bVSync == Before.bVSync && Held.Quality == Before.Quality
        && Held.WindowMode == EWindowMode::WindowedFullscreen && Held.Resolution == Desktop);
    LDLocalSettings::HoldBorderlessDesktop(*Settings);
    TestTrue(TEXT("Holding it again changes nothing"),
        Settings->GetFullscreenMode() == EWindowMode::WindowedFullscreen && Settings->GetScreenResolution() == Desktop
        && FLDDisplaySettings::Read(*Settings) == Held);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalDisplayProductDefaultsTest, "Lockdown.Rules.LocalDisplayProductDefaults",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalDisplayProductDefaultsTest::RunTest(const FString& Parameters)
{
    auto* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"));
    int32 EngineVSync = 0;
    if (!TestNotNull(TEXT("The engine VSync console variable exists"), VSync)
        || !TestTrue(TEXT("The engine VSync default is a number"), LexTryParseString(EngineVSync, *VSync->GetDefaultValue()))) { return false; }
    // A detached live owner whose every restorable value differs from the product defaults; no real viewport is touched.
    auto* Live = NewObject<UGameUserSettings>();
    Live->SetVSyncEnabled(EngineVSync == 0);
    Live->ScalabilityQuality.SetFromSingleQualityLevel(0);
    const auto Before = FLDDisplaySettings::Read(*Live);
    FLDDisplaySettings Defaults;
    FString Error;
    if (!TestTrue(TEXT("Product defaults resolve"),
        FLDDisplaySettings::ProductDefaults(*Live, Defaults, Error) && Error.IsEmpty())) { return false; }
    TestTrue(TEXT("Computing the defaults never modifies the live settings owner"), FLDDisplaySettings::Read(*Live) == Before);
    TestTrue(TEXT("VSync is the engine's r.VSync default, not the live value"),
        Defaults.bVSync == (EngineVSync != 0) && Defaults.bVSync != Before.bVSync);
    Scalability::FQualityLevels EngineQuality;
    EngineQuality.SetDefaults();
    const auto& Q = Defaults.Quality;
    TestTrue(TEXT("Every quality group is the engine default level"),
        Q.ViewDistanceQuality == EngineQuality.ViewDistanceQuality && Q.AntiAliasingQuality == EngineQuality.AntiAliasingQuality
        && Q.ShadowQuality == EngineQuality.ShadowQuality && Q.GlobalIlluminationQuality == EngineQuality.GlobalIlluminationQuality
        && Q.ReflectionQuality == EngineQuality.ReflectionQuality && Q.PostProcessQuality == EngineQuality.PostProcessQuality
        && Q.TextureQuality == EngineQuality.TextureQuality && Q.EffectsQuality == EngineQuality.EffectsQuality
        && Q.FoliageQuality == EngineQuality.FoliageQuality && Q.ShadingQuality == EngineQuality.ShadingQuality
        && Q.LandscapeQuality == EngineQuality.LandscapeQuality);
    TestTrue(TEXT("The default quality is not the live Low preset"), Q != Before.Quality && Q.GetSingleQualityLevel() != 0);
    TestTrue(TEXT("The product defaults are valid display settings"), Defaults.IsValid());
    TestFalse(TEXT("Product defaults are not the current values that ResetToCurrentSettings keeps"), Defaults == Before);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalDisplayRenderScaleTest, "Lockdown.Rules.LocalDisplayRenderScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalDisplayRenderScaleTest::RunTest(const FString& Parameters)
{
    // Issue #18. A private scalability variable stands in for r.ScreenPercentage, so other tests never see a changed scale.
    auto& Console = IConsoleManager::Get();
    const TCHAR* Name = TEXT("ld.Test.RenderScale");
    if (IConsoleVariable* Stale = Console.FindConsoleVariable(Name)) { Console.UnregisterConsoleObject(Stale, false); }
    IConsoleVariable* Scale = Console.RegisterConsoleVariable(Name, 0.f, TEXT("Lockdown render scale test variable."), ECVF_Scalability);
    if (!TestNotNull(TEXT("The test render scale registers"), Scale)) { return false; }
    ON_SCOPE_EXIT { Console.UnregisterConsoleObject(Scale, false); };
    Scale->Set(50.f, ECVF_SetByScalability);
    TestTrue(TEXT("A non-default quality keeps its scale: the engine applies it"),
        LDLocalSettings::ApplyRenderScale(*Scale, 50.f) && Scale->GetFloat() == 50.f);
    TestTrue(TEXT("The default (0) drops the earlier scalability scale at once"),
        LDLocalSettings::ApplyRenderScale(*Scale, 0.f) && Scale->GetFloat() == 0.f
        && (Scale->GetFlags() & ECVF_SetByMask) == ECVF_SetByConstructor);
    TestTrue(TEXT("Applying the default again is harmless"), LDLocalSettings::ApplyRenderScale(*Scale, 0.f) && Scale->GetFloat() == 0.f);
    Scale->Set(50.f, ECVF_SetByScalability);
    Scale->Set(80.f, ECVF_SetByProjectSetting);
    TestTrue(TEXT("A project screen percentage outranks scalability and is what the default returns to"),
        Scale->GetFloat() == 80.f && LDLocalSettings::ApplyRenderScale(*Scale, 0.f) && Scale->GetFloat() == 80.f
        && (Scale->GetFlags() & ECVF_SetByMask) == ECVF_SetByProjectSetting);

    // The real engine path: sg.ResolutionQuality 0 never touches r.ScreenPercentage, which is the defect being fixed.
    IConsoleVariable* Screen = Console.FindConsoleVariable(TEXT("r.ScreenPercentage"));
    if (!TestNotNull(TEXT("The engine screen percentage exists"), Screen)) { return false; }
    if ((Screen->GetFlags() & ECVF_SetByMask) > ECVF_SetByScalability)
    {
        AddInfo(TEXT("r.ScreenPercentage is set above scalability in this process; the engine-path reproduction is skipped."));
        return true;
    }
    const Scalability::FQualityLevels Saved = Scalability::GetQualityLevels();
    const float Baseline = Screen->GetFloat();
    ON_SCOPE_EXIT
    {
        Scalability::SetQualityLevels(Saved);
        if (Saved.ResolutionQuality == 0.f) { LDLocalSettings::ApplyRenderScale(*Screen, 0.f); }
    };
    if (Saved.ResolutionQuality != 0.f) { Scalability::FQualityLevels Reset = Saved; Reset.ResolutionQuality = 0.f; Scalability::SetQualityLevels(Reset); }
    LDLocalSettings::ApplyRenderScale(*Screen, 0.f);
    const float ProjectDefault = Screen->GetFloat();
    Scalability::FQualityLevels Low = Saved;
    Low.ResolutionQuality = ProjectDefault == 50.f ? 60.f : 50.f;
    Scalability::SetQualityLevels(Low);
    TestEqual(TEXT("A quality level's render scale reaches r.ScreenPercentage"), Screen->GetFloat(), Low.ResolutionQuality);
    Scalability::FQualityLevels Defaults = Low;
    Defaults.ResolutionQuality = 0.f;
    Scalability::SetQualityLevels(Defaults);
    TestEqual(TEXT("The engine leaves the earlier render scale in force for the default (0)"), Screen->GetFloat(), Low.ResolutionQuality);
    TestTrue(TEXT("ApplyRenderScale returns the project default immediately"),
        LDLocalSettings::ApplyRenderScale(*Screen, Defaults.ResolutionQuality) && Screen->GetFloat() == ProjectDefault);
    AddInfo(FString::Printf(TEXT("Baseline r.ScreenPercentage %.2f, project default %.2f."), Baseline, ProjectDefault));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalDisplayPersistenceTest, "Lockdown.Rules.LocalDisplayPersistenceReadback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalDisplayPersistenceTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto Expected = DisplayFixture();
    auto Verify = [&]() { return LDLocalSettings::VerifyDisplaySettingsFile(Fixture.DisplayFile, Fixture.QualityFile,
        TEXT("/Script/Engine.GameUserSettings"), Expected); };
    TestTrue(TEXT("Missing display file is not successful void SaveSettings"),
        Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    TestTrue(TEXT("Write actual display fixture"), FFileHelper::SaveStringToFile(DisplayIni(Expected), *Fixture.DisplayFile));
    TestTrue(TEXT("Missing separate quality file cannot be masked by display success"),
        Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    TestTrue(TEXT("Write actual quality fixture"), FFileHelper::SaveStringToFile(QualityIni(Expected), *Fixture.QualityFile));
    TestTrue(TEXT("Verified requires both actual files"), Verify().IsSaved());
    auto Changed = Expected;
    Changed.bVSync = true;
    TestTrue(TEXT("Modify disk without modifying the expected in-memory state"),
        FFileHelper::SaveStringToFile(DisplayIni(Changed), *Fixture.DisplayFile));
    TestTrue(TEXT("Readback does not trust stale cached VSync"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    for (const TCHAR* MissingLine : {
        TEXT("FullscreenMode=1\n"),
        TEXT("ResolutionSizeX=1920\n"),
        TEXT("ResolutionSizeY=1080\n"),
        TEXT("FrameRateLimit=0.00\n") })
    {
        TestTrue(TEXT("Write display fixture missing one required display field"),
            FFileHelper::SaveStringToFile(DisplayIni(Expected).Replace(MissingLine, TEXT("")), *Fixture.DisplayFile));
        TestTrue(FString::Printf(TEXT("Missing %s must fail readback"), MissingLine),
            Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    }
    Changed = Expected;
    Changed.WindowMode = EWindowMode::Windowed;
    TestTrue(TEXT("Write mismatched FullscreenMode"), FFileHelper::SaveStringToFile(DisplayIni(Changed), *Fixture.DisplayFile));
    TestTrue(TEXT("Mismatched FullscreenMode fails readback"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    Changed = Expected;
    Changed.Resolution = FIntPoint(1280, 720);
    TestTrue(TEXT("Write mismatched Resolution"), FFileHelper::SaveStringToFile(DisplayIni(Changed), *Fixture.DisplayFile));
    TestTrue(TEXT("Mismatched Resolution fails readback"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    Changed = Expected;
    Changed.FrameRateLimit = 144.f;
    TestTrue(TEXT("Write mismatched FrameRateLimit"), FFileHelper::SaveStringToFile(DisplayIni(Changed), *Fixture.DisplayFile));
    TestTrue(TEXT("Mismatched FrameRateLimit fails readback"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    TestTrue(TEXT("Restore confirmed display fixture"), FFileHelper::SaveStringToFile(DisplayIni(Expected), *Fixture.DisplayFile));
    Changed = Expected;
    Changed.Quality.TextureQuality = 4;
    TestTrue(TEXT("Change one quality field on disk"), FFileHelper::SaveStringToFile(QualityIni(Changed), *Fixture.QualityFile));
    TestTrue(TEXT("Every relevant quality field is verified"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    TestTrue(TEXT("Write invalid numeric disk value"), FFileHelper::SaveStringToFile(
        QualityIni(Expected).Replace(TEXT("sg.ViewDistanceQuality=1"), TEXT("sg.ViewDistanceQuality=1garbage")), *Fixture.QualityFile));
    TestTrue(TEXT("Malformed numbers do not parse as expected defaults"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    for (const auto& Invalid : {TPair<const TCHAR*, float>(TEXT("71.13junk"), 71.13f),
        TPair<const TCHAR*, float>(TEXT("0junk"), 0.f), TPair<const TCHAR*, float>(TEXT("NaN"), 0.f),
        TPair<const TCHAR*, float>(TEXT("Inf"), 0.f), TPair<const TCHAR*, float>(TEXT("."), 0.f),
        TPair<const TCHAR*, float>(TEXT("1e"), 1.f), TPair<const TCHAR*, float>(TEXT("1e9999"), 0.f)})
    {
        Expected.Quality.ResolutionQuality = Invalid.Value;
        const FString Prefix = FString::Printf(TEXT("sg.ResolutionQuality=%.6f"), Expected.Quality.ResolutionQuality);
        TestTrue(TEXT("Write malformed float with an otherwise matching numeric prefix"), FFileHelper::SaveStringToFile(
            QualityIni(Expected).Replace(*Prefix, *(FString(TEXT("sg.ResolutionQuality=")) + Invalid.Key)), *Fixture.QualityFile));
        TestTrue(TEXT("Malformed scale is never persistence verified"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    }
    Expected.Quality.ResolutionQuality = 0.00001f;
    FConfigFile Scientific;
    Scientific.ProcessInputFileContents(QualityIni(Expected), Fixture.QualityFile);
    Scientific.SetFloat(TEXT("ScalabilityGroups"), TEXT("sg.ResolutionQuality"), Expected.Quality.ResolutionQuality);
    TestTrue(TEXT("Native SetFloat producer writes scientific notation fixture"), Scientific.Write(Fixture.QualityFile));
    TestTrue(TEXT("Valid native scientific notation is persistence verified"), Verify().IsSaved());
    TestTrue(TEXT("Remove actual display fixture"), IFileManager::Get().Delete(*Fixture.DisplayFile, false, false, true));
    TestTrue(TEXT("A removed actual file cannot be verified from memory"), Verify().Status == ELDLocalSettingsSaveStatus::ReadbackFailed);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsAtomicReplaceFailureTest, "Lockdown.Rules.LocalSettingsAtomicReplaceFailure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsAtomicReplaceFailureTest::RunTest(const FString& Parameters)
{
#if PLATFORM_WINDOWS
    FLocalSettingsFixture Fixture(*this);
    auto* Settings = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    if (!TestTrue(TEXT("Create an existing verified save"), Settings->SaveLocalSettings().IsSaved())) { return false; }
    TArray<uint8> Before, After;
    if (!TestTrue(TEXT("Read original verified bytes"), FFileHelper::LoadFileToArray(Before, *Fixture.Storage.Filename()))) { return false; }
    FString Path = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*Fixture.Storage.Filename());
    Path.ReplaceInline(TEXT("/"), TEXT("\\"));
    HANDLE Lock = ::CreateFileW(*Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!TestTrue(TEXT("Hold the existing destination without delete sharing"), Lock != INVALID_HANDLE_VALUE)) { return false; }
    FString Error;
    TestTrue(TEXT("New applied preference is valid"), Settings->SetAppliedZoom(1600, Error));
    const auto Failed = Settings->SaveLocalSettings();
    TestTrue(TEXT("Release the exact destination handle"), ::CloseHandle(Lock) != 0);
    TestTrue(TEXT("Atomic replacement failure is explicit"), Failed.Status == ELDLocalSettingsSaveStatus::WriteFailed);
    TestTrue(TEXT("The destination still contains every original verified byte"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
    const auto Original = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The last known-good save remains loadable"),
        Original.Status == ELDLocalSettingsLoadStatus::Loaded && Original.Settings && Original.Settings->Zoom == LDCamera::DefaultArmLength);
    TestTrue(TEXT("Failed replacement retains the newly applied dirty value"), Settings->IsDirty() && Settings->Zoom == 1600);
    TArray<FString> TemporaryFiles;
    IFileManager::Get().FindFiles(TemporaryFiles, *(Fixture.Storage.Filename() + TEXT(".tmp-*")), true, false);
    TestTrue(TEXT("Only the failed temporary candidate was removed"), TemporaryFiles.IsEmpty());
    TestTrue(TEXT("Retry replaces the existing file after its lock is released"), Settings->SaveLocalSettings().IsSaved());
    const auto Updated = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Retry reads back the new value"), Updated.Status == ELDLocalSettingsLoadStatus::Loaded
        && Updated.Settings && Updated.Settings->Zoom == 1600);
    return true;
#else
    AddError(TEXT("This storage failure test requires the supported Windows platform."));
    return false;
#endif
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsMetadataReadFailureTest, "Lockdown.Rules.LocalSettingsMetadataReadFailure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsMetadataReadFailureTest::RunTest(const FString& Parameters)
{
#if PLATFORM_WINDOWS
    FLocalSettingsFixture Fixture(*this);
    auto* Settings = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    FString Error;
    TestTrue(TEXT("Prepare an existing nondefault preference"), Settings->SetAppliedZoom(1550, Error));
    if (!TestTrue(TEXT("Persist the original existing save"), Settings->SaveLocalSettings().IsSaved())) { return false; }
    TArray<uint8> Before, After;
    TestTrue(TEXT("Read last good bytes"), FFileHelper::LoadFileToArray(Before, *Fixture.Storage.Filename()));
    FString Path = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*Fixture.Storage.Filename());
    Path.ReplaceInline(TEXT("/"), TEXT("\\"));
    HANDLE File = ::CreateFileW(*Path, DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!TestTrue(TEXT("Open only the existing fixture for a reversible metadata failure"), File != INVALID_HANDLE_VALUE)) { return false; }
    FILE_DISPOSITION_INFO Pending{1};
    if (!TestTrue(TEXT("Temporarily mark the open fixture delete-pending"),
        ::SetFileInformationByHandle(File, FileDispositionInfo, &Pending, sizeof(Pending)) != 0))
    {
        ::CloseHandle(File);
        return false;
    }
    const DWORD Attributes = ::GetFileAttributesW(*Path);
    const DWORD MetadataError = Attributes == INVALID_FILE_ATTRIBUTES ? ::GetLastError() : ERROR_SUCCESS;
    const auto Failed = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    FILE_DISPOSITION_INFO Keep{};
    const bool Restored = ::SetFileInformationByHandle(File, FileDispositionInfo, &Keep, sizeof(Keep)) != 0;
    const bool Closed = ::CloseHandle(File) != 0;
    if (!TestTrue(TEXT("Restore the fixture's metadata access before closing it"), Restored && Closed)) { return false; }
    TestTrue(TEXT("The real Windows metadata failure is not a definitive missing path"),
        Attributes == INVALID_FILE_ATTRIBUTES && MetadataError != ERROR_SUCCESS
        && MetadataError != ERROR_FILE_NOT_FOUND && MetadataError != ERROR_PATH_NOT_FOUND);
    TestTrue(TEXT("Metadata failure on an existing file is ReadFailed, never Missing"),
        Failed.Status == ELDLocalSettingsLoadStatus::ReadFailed);
    TestNull(TEXT("Metadata failure never supplies dirty defaults for automatic flush"), Failed.Settings);
    // Reproduce the old delayed overwrite if a failed probe ever supplies flushable defaults again.
    if (Failed.Settings) { Failed.Settings->SaveLocalSettings(); }
    TestTrue(TEXT("Restored access did not allow defaults to overwrite the existing file"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
    const auto Accessible = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Restored access reloads the original preference rather than defaults"),
        Accessible.Status == ELDLocalSettingsLoadStatus::Loaded && Accessible.Settings && Accessible.Settings->Zoom == 1550);
    return true;
#else
    AddError(TEXT("This metadata failure test requires the supported Windows platform."));
    return false;
#endif
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalDisplayNativeSaveFlushTest, "Lockdown.Rules.LocalDisplayNativeSaveFlush",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalDisplayNativeSaveFlushTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    FConfigCacheIni Cache(EConfigCacheType::DiskBacked);
    FConfigFile Display, Quality;
    Cache.Add(Fixture.DisplayFile, Display);
    Cache.Add(Fixture.QualityFile, Quality);
    auto* Settings = NewObject<UGameUserSettings>();
    Settings->SetVSyncEnabled(false);
    Settings->ScalabilityQuality = Scalability::GetQualityLevels();
    auto Expected = FLDDisplaySettings::Read(*Settings);
    const FString Section = Settings->GetClass()->GetPathName();
    TestFalse(TEXT("No display INI fixture is prewritten"), IFileManager::Get().FileExists(*Fixture.DisplayFile));
    TestFalse(TEXT("No quality INI fixture is prewritten"), IFileManager::Get().FileExists(*Fixture.QualityFile));
    // Exercise SaveSettings' native writers with explicit isolated targets, without its global path reload.
    {
        TGuardValue<FConfigCacheIni*> IsolatedCache(GConfig, &Cache);
        Scalability::SaveState(Fixture.QualityFile);
        Settings->SaveConfig(CPF_Config, *Fixture.DisplayFile, &Cache, false);
    }
    TestTrue(TEXT("Native UObject config writer produced the display file"), IFileManager::Get().FileExists(*Fixture.DisplayFile));
    TestFalse(TEXT("Scalability SaveState stages, but does not flush, the separate quality file"), IFileManager::Get().FileExists(*Fixture.QualityFile));
    TestTrue(TEXT("Readback cannot pretend staged editor quality is persisted"),
        LDLocalSettings::VerifyDisplaySettingsFile(Fixture.DisplayFile, Fixture.QualityFile, Section, Expected).Status
            == ELDLocalSettingsSaveStatus::ReadbackFailed);
    TestTrue(TEXT("The real post-save path flushes and verifies the separate quality target"),
        LDLocalSettings::FlushAndVerifyDisplaySettingsFiles(Cache, Fixture.DisplayFile, Fixture.QualityFile, Section, Expected).IsSaved());
    TArray<uint8> Before, After;
    TestTrue(TEXT("Read verified native quality bytes"), FFileHelper::LoadFileToArray(Before, *Fixture.QualityFile));
    Expected.Quality.TextureQuality = (Expected.Quality.TextureQuality + 1) % 5;
    Cache.SetInt(TEXT("ScalabilityGroups"), TEXT("sg.TextureQuality"), Expected.Quality.TextureQuality, Fixture.QualityFile);
    Cache.FindConfigFile(Fixture.QualityFile)->NoSave = true;
    TestTrue(TEXT("A pre-existing editor quality write prohibition is surfaced"),
        LDLocalSettings::FlushAndVerifyDisplaySettingsFiles(Cache, Fixture.DisplayFile, Fixture.QualityFile, Section, Expected).Status
            == ELDLocalSettingsSaveStatus::WriteFailed);
    TestTrue(TEXT("Saving never clears somebody else's NoSave policy"), Cache.FindConfigFile(Fixture.QualityFile)->NoSave);
    TestTrue(TEXT("Blocked save preserved the previous quality file"),
        FFileHelper::LoadFileToArray(After, *Fixture.QualityFile) && Before == After);
    Cache.FindConfigFile(Fixture.QualityFile)->NoSave = false;
    TestTrue(TEXT("Retry flushes pending quality after its owner restores write access"),
        LDLocalSettings::FlushAndVerifyDisplaySettingsFiles(Cache, Fixture.DisplayFile, Fixture.QualityFile, Section, Expected).IsSaved());
    FConfigCacheIni NamedCache(EConfigCacheType::DiskBacked);
    auto* DisplayBranch = NamedCache.FindBranch(FName(TEXT("GameUserSettings")), TEXT("GameUserSettings"));
    auto* QualityBranch = NamedCache.FindBranch(FName(TEXT("Engine")), TEXT("Engine"));
    if (!TestNotNull(TEXT("Known display config identifier exists"), DisplayBranch)
        || !TestNotNull(TEXT("Independent known config identifier exists"), QualityBranch)) { return false; }
    DisplayBranch->IniPath = Fixture.DisplayFile;
    QualityBranch->IniPath = Fixture.QualityFile;
    FString Physical, ResolutionError;
    TestTrue(TEXT("Known config identifier resolves to its real destination, not the working directory"),
        LDLocalSettings::ResolveConfigDestination(NamedCache, TEXT("GameUserSettings"), Physical, ResolutionError)
        && FPaths::IsSamePath(Physical, IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*Fixture.DisplayFile)));
    TestTrue(TEXT("Separate quality identifier resolves independently"),
        LDLocalSettings::ResolveConfigDestination(NamedCache, TEXT("Engine"), Physical, ResolutionError)
        && FPaths::IsSamePath(Physical, IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*Fixture.QualityFile)));
    QualityBranch->IniPath.Reset();
    TestFalse(TEXT("Missing destination cannot fall back to a relative config identifier"),
        LDLocalSettings::ResolveConfigDestination(NamedCache, TEXT("Engine"), Physical, ResolutionError));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsQuickCastTest, "Lockdown.Rules.LocalSettingsQuickCast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsQuickCastTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit quick cast fixture"));
    FString Error;
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestTrue(TEXT("Quick cast is on by default and Follow defaults to Y"),
        Applied->GetQuickCast() && GetDefault<ULDControlSettings>()->bQuickCast
        && Applied->Key(TEXT("Follow")) == EKeys::Y);
    auto* Draft = Applied->CreateDraft();
    Draft->bQuickCast = false;
    TestTrue(TEXT("Applying a draft turns quick cast off"), Applied->ApplyLocalSettings(*Draft, Error) && !Applied->GetQuickCast());
    TestTrue(TEXT("Quick cast off is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores quick cast off"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && !Loaded.Settings->GetQuickCast());
    Draft = Applied->CreateDraft();
    Draft->bQuickCast = true;
    TestTrue(TEXT("Applying a draft turns quick cast back on"), Applied->ApplyLocalSettings(*Draft, Error) && Applied->GetQuickCast());
    TestTrue(TEXT("Quick cast on is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores quick cast on"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->GetQuickCast());

    // Schema 24 -> current preserves both saved bQuickCast values (false and true) and any saved Follow binding (such as Home).
    for (const bool bSavedQuick : {false, true})
    {
        auto* Schema24 = NewObject<ULDControlSettings>();
        Schema24->ResetBindings();
        Schema24->Bindings.Add(TEXT("Follow"), EKeys::Home);
        Schema24->PlayerName = TEXT("老玩家");
        Schema24->bQuickCast = bSavedQuick;
        const TArray<uint8> Schema24Bytes = FixtureBytes(*Schema24, 24, 0);
        const auto Migrated24 = Fixture.WriteLoad(Schema24Bytes);
        TestTrue(TEXT("Schema 24 migrates to the current schema while preserving saved bQuickCast and saved Follow binding"),
            Migrated24.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated24.Settings
            && Migrated24.Settings->GetQuickCast() == bSavedQuick
            && Migrated24.Settings->Key(TEXT("Follow")) == EKeys::Home
            && Migrated24.Settings->IsDirty());
        TestTrue(TEXT("Saving migrated schema 24 writes the current schema cleanly"), Migrated24.Settings && Migrated24.Settings->SaveLocalSettings().IsSaved());
        uint32 DiskSchema = 0;
        TestTrue(TEXT("Rewritten file carries the current schema"), FixtureFileSchema(Fixture.Storage.Filename(), DiskSchema)
            && DiskSchema == uint32(ULDControlSettings::CurrentSchema));
    }

    // A schema 9 file has no quick cast field: it migrates deterministically with quick cast off, whatever the writer held.
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    Values->bQuickCast = true;
    Values->Zoom = 1400;
    const auto Migrated = Fixture.WriteLoad(FixtureBytes(*Values, QuickCastlessFixtureSchema, 0));
    TestTrue(TEXT("A schema 9 file migrates explicitly with quick cast off and its other preferences kept"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && !Migrated.Settings->GetQuickCast()
        && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive) && Migrated.Message.Contains(TEXT("快速施法默认关闭")));

    // A stored flag other than 0 or 1 is malformed, never read as on.
    TArray<uint8> Bad = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    Values->bQuickCast = false;
    const TArray<uint8> Good = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    int32 FlagAt = INDEX_NONE;
    for (int32 Index = 12; Index < Good.Num() && Index < Bad.Num(); ++Index) { if (Good[Index] != Bad[Index]) { FlagAt = Index; break; } }
    if (TestTrue(TEXT("The quick cast byte is located in the fixture"), FlagAt != INDEX_NONE))
    {
        Bad[FlagAt] = 2;
        const uint32 Checksum = FCrc::MemCrc32(Bad.GetData() + 12, Bad.Num() - 12);
        FMemory::Memcpy(Bad.GetData() + 8, &Checksum, sizeof(Checksum));
        Fixture.Write(Bad);
        TestTrue(TEXT("A malformed quick cast flag is corrupt"), ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    }
    return true;
}

// #167: the auto attack after a cast is a saved local control preference, on by default.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsAutoAttackAfterCastTest, "Lockdown.Rules.LocalSettingsAutoAttackAfterCast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsAutoAttackAfterCastTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit auto attack fixture"));
    FString Error;
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestTrue(TEXT("Auto attack after a cast is on by default"),
        Applied->GetAutoAttackAfterCast() && GetDefault<ULDControlSettings>()->bAutoAttackAfterCast);
    auto* Draft = Applied->CreateDraft();
    Draft->bAutoAttackAfterCast = false;
    TestTrue(TEXT("Applying a draft turns it off"), Applied->ApplyLocalSettings(*Draft, Error) && !Applied->GetAutoAttackAfterCast());
    TestTrue(TEXT("The choice is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores the off choice"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && !Loaded.Settings->GetAutoAttackAfterCast());

    // A schema 17 file has no such field: it migrates with the setting on and keeps every other preference.
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    Values->bQuickCast = true;
    Values->bAutoAttackAfterCast = false;
    Values->Bindings.Remove(TEXT("SkillE"));
    const auto Before = FixtureBytes(*Values, AutoAttacklessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(Before);
    TestTrue(TEXT("A schema 17 file migrates with the auto attack on and its other preferences kept"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->GetAutoAttackAfterCast()
        && Migrated.Settings->GetQuickCast() && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Settings->Key(TEXT("SkillE")) == EKeys::E && Migrated.Settings->IsDirty()
        && Migrated.Message.Contains(TEXT("施法后自动攻击默认开启")));
    TArray<uint8> After;
    TestTrue(TEXT("Loading a schema 17 file does not rewrite it"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);

    // A stored flag other than 0 or 1 is malformed, never read as on.
    TArray<uint8> Bad = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    Values->bAutoAttackAfterCast = true;
    const TArray<uint8> Good = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    int32 FlagAt = INDEX_NONE;
    for (int32 Index = 12; Index < Good.Num() && Index < Bad.Num(); ++Index) { if (Good[Index] != Bad[Index]) { FlagAt = Index; break; } }
    if (TestTrue(TEXT("The auto attack byte is located in the fixture"), FlagAt != INDEX_NONE))
    {
        Bad[FlagAt] = 2;
        const uint32 Checksum = FCrc::MemCrc32(Bad.GetData() + 12, Bad.Num() - 12);
        FMemory::Memcpy(Bad.GetData() + 8, &Checksum, sizeof(Checksum));
        Fixture.Write(Bad);
        TestTrue(TEXT("A malformed auto attack flag is corrupt"), ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    }

    auto* Reset = Applied->CreateDraft();
    Reset->ResetPreferenceGroup(ELDPreferenceGroup::Controls);
    TestTrue(TEXT("Restoring the controls group turns it back on"), Reset->bAutoAttackAfterCast);
    return true;
}

// 自施技能长按预览 (schema 34): a saved local control preference, off by default; a schema 33 file migrates with it off.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsSelfCastHoldTest, "Lockdown.Rules.LocalSettingsSelfCastHold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsSelfCastHoldTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit self-cast hold fixture"));
    FString Error;
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestFalse(TEXT("The self-cast hold is off by default"), Applied->GetSelfCastHold() || GetDefault<ULDControlSettings>()->bSelfCastHold);
    auto* Draft = Applied->CreateDraft();
    Draft->bSelfCastHold = true;
    TestTrue(TEXT("Applying a draft turns it on"), Applied->ApplyLocalSettings(*Draft, Error) && Applied->GetSelfCastHold());
    TestTrue(TEXT("The choice is saved and verified from disk"), Applied->SaveLocalSettings().IsSaved());
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A current-schema round trip restores the on choice"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->GetSelfCastHold());

    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    Values->bAutoAttackAfterCast = false;
    Values->bSelfCastHold = true;
    const auto Before = FixtureBytes(*Values, SelfHoldlessFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(Before);
    TestTrue(TEXT("A schema 33 file migrates with the hold off and its other preferences kept"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && !Migrated.Settings->GetSelfCastHold()
        && !Migrated.Settings->GetAutoAttackAfterCast() && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Settings->IsDirty() && Migrated.Message.Contains(TEXT("自施技能默认按下即发")));

    // A stored flag other than 0 or 1 is malformed, never read as on.
    Values->bSelfCastHold = false;
    TArray<uint8> Bad = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    Values->bSelfCastHold = true;
    const TArray<uint8> Good = FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0);
    int32 FlagAt = INDEX_NONE;
    for (int32 Index = 12; Index < Good.Num() && Index < Bad.Num(); ++Index) { if (Good[Index] != Bad[Index]) { FlagAt = Index; break; } }
    if (TestTrue(TEXT("The self-cast hold byte is located in the fixture"), FlagAt != INDEX_NONE))
    {
        Bad[FlagAt] = 2;
        const uint32 Checksum = FCrc::MemCrc32(Bad.GetData() + 12, Bad.Num() - 12);
        FMemory::Memcpy(Bad.GetData() + 8, &Checksum, sizeof(Checksum));
        Fixture.Write(Bad);
        TestTrue(TEXT("A malformed self-cast hold flag is corrupt"), ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    }

    auto* Reset = Applied->CreateDraft();
    Reset->ResetPreferenceGroup(ELDPreferenceGroup::Controls);
    TestFalse(TEXT("Restoring the controls group turns it back off"), Reset->bSelfCastHold);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsDashMigrationTest, "Lockdown.Rules.LocalSettingsDashMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsDashMigrationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit dash fixture"));
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    Values->bQuickCast = true;
    Values->Zoom = 1400;
    Values->Bindings.Remove(TEXT("Dash"));
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    const auto Migrated = Fixture.WriteLoad(FixtureBytes(*Values, DashlessFixtureSchema, 0));
    TestTrue(TEXT("A schema 10 file keeps every preference and binding and takes the default D for the new dash"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->Valid()
        && Migrated.Settings->Key(TEXT("Dash")) == EKeys::D && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && Migrated.Settings->GetQuickCast() && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Message.Contains(FString(TEXT("“"))+LDTerms::Dash+TEXT("”键使用默认值")));
    TestTrue(TEXT("The migrated values are dirty until the next verified save"),
        Migrated.Settings && Migrated.Settings->IsDirty() && !Migrated.Settings->NeedsRecovery());

    const auto Older = Fixture.WriteLoad(FixtureBytes(*Values, QuickCastlessFixtureSchema, 0));
    TestTrue(TEXT("An older migrated layout also takes the default dash key"),
        Older.Status == ELDLocalSettingsLoadStatus::Migrated && Older.Settings && Older.Settings->Key(TEXT("Dash")) == EKeys::D
        && Older.Message.Contains(TEXT("快速施法默认关闭")) && Older.Message.Contains(FString(TEXT("“"))+LDTerms::Dash+TEXT("”键使用默认值")));

    // The player already put D on another action: the dash is never given a colliding key or another key silently.
    Values->Bindings.Add(TEXT("Skill1"), EKeys::D);
    const auto Taken = Fixture.WriteLoad(FixtureBytes(*Values, DashlessFixtureSchema, 0));
    TestTrue(TEXT("A layout holding D elsewhere is refused with recovery, naming the missing dash"),
        Taken.Status == ELDLocalSettingsLoadStatus::Corrupt && !Taken.Settings && Taken.RecoverablePreferences
        && Taken.Message.Contains(TEXT("Dash")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsScoreboardMigrationTest, "Lockdown.Rules.LocalSettingsScoreboardMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsScoreboardMigrationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit scoreboard fixture"));
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("王小明");
    Values->bQuickCast = true;
    Values->Zoom = 2100;
    Values->Bindings.Remove(TEXT("Scoreboard"));
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    const auto Migrated = Fixture.WriteLoad(FixtureBytes(*Values, ScoreboardlessFixtureSchema, 0));
    TestTrue(TEXT("A schema 13 file keeps every preference, binding and its current-range zoom and takes Tab for the scoreboard"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->Valid()
        && Migrated.Settings->Key(TEXT("Scoreboard")) == EKeys::Tab && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && Migrated.Settings->Zoom == 2100.f && Migrated.Settings->GetQuickCast()
        && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Message.Contains(FString(TEXT("“"))+LDTerms::Scoreboard+TEXT("”键使用默认值")));
    TestTrue(TEXT("The migrated values are dirty until the next verified save"),
        Migrated.Settings && Migrated.Settings->IsDirty() && !Migrated.Settings->NeedsRecovery());

    Values->Bindings.Remove(TEXT("Dash"));
    Values->Zoom = 1400;
    const auto Older = Fixture.WriteLoad(FixtureBytes(*Values, DashlessFixtureSchema, 0));
    TestTrue(TEXT("A layout older than the dash takes both new default keys"),
        Older.Status == ELDLocalSettingsLoadStatus::Migrated && Older.Settings && Older.Settings->Key(TEXT("Dash")) == EKeys::D
        && Older.Settings->Key(TEXT("Scoreboard")) == EKeys::Tab && Older.Message.Contains(FString(TEXT("“"))+LDTerms::Scoreboard+TEXT("”键使用默认值")));
    Values->Bindings.Add(TEXT("Dash"), EKeys::D);

    // The player already put Tab on another action: the scoreboard is never given a colliding key.
    Values->Bindings.Add(TEXT("Skill1"), EKeys::Tab);
    const auto Taken = Fixture.WriteLoad(FixtureBytes(*Values, ScoreboardlessFixtureSchema, 0));
    TestTrue(TEXT("A layout holding Tab elsewhere is refused with recovery, naming the missing scoreboard"),
        Taken.Status == ELDLocalSettingsLoadStatus::Corrupt && !Taken.Settings && Taken.RecoverablePreferences
        && Taken.Message.Contains(TEXT("Scoreboard")));

    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    const auto Current = Fixture.WriteLoad(FixtureBytes(*Values));
    TestTrue(TEXT("The current schema never repairs a missing scoreboard binding"),
        Current.Status == ELDLocalSettingsLoadStatus::Corrupt && !Current.Settings && Current.RecoverablePreferences);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsMarkMigrationTest, "Lockdown.Rules.LocalSettingsMarkMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsMarkMigrationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit mark fixture"));
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    TestTrue(TEXT("The playtest mark defaults to F9"), Values->Key(TEXT("Mark")) == EKeys::F9);
    Values->PlayerName = TEXT("王小明");
    Values->bShowFPS = true;
    Values->Bindings.Remove(TEXT("Mark"));
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    const auto Migrated = Fixture.WriteLoad(FixtureBytes(*Values, MarklessFixtureSchema, 0));
    TestTrue(TEXT("A schema 15 file keeps every preference and binding and takes F9 for the mark"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->Valid()
        && Migrated.Settings->Key(TEXT("Mark")) == EKeys::F9 && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && Migrated.Settings->bShowFPS && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Message.Contains(TEXT("“标记”键使用默认值")));
    TestTrue(TEXT("The migrated values are dirty until the next verified save"),
        Migrated.Settings && Migrated.Settings->IsDirty() && Migrated.Settings->SaveLocalSettings().IsSaved());
    const auto Saved = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The saved file loads as the current schema with the mark key"),
        Saved.Status == ELDLocalSettingsLoadStatus::Loaded && Saved.Settings && Saved.Settings->Key(TEXT("Mark")) == EKeys::F9);

    const auto Older = Fixture.WriteLoad(FixtureBytes(*Values, DiagnosticslessFixtureSchema, 0));
    TestTrue(TEXT("A schema 14 file also takes the mark key next to its diagnostics defaults"),
        Older.Status == ELDLocalSettingsLoadStatus::Migrated && Older.Settings && Older.Settings->Key(TEXT("Mark")) == EKeys::F9
        && !Older.Settings->bShowFPS && Older.Message.Contains(TEXT("网络诊断")) && Older.Message.Contains(TEXT("“标记”键使用默认值")));

    // The player already put F9 on another action: the mark is never given a colliding key.
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F9);
    const auto Taken = Fixture.WriteLoad(FixtureBytes(*Values, MarklessFixtureSchema, 0));
    TestTrue(TEXT("A layout holding F9 elsewhere is refused with recovery, naming the missing mark"),
        Taken.Status == ELDLocalSettingsLoadStatus::Corrupt && !Taken.Settings && Taken.RecoverablePreferences
        && Taken.Message.Contains(TEXT("Mark")));

    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    const auto Current = Fixture.WriteLoad(FixtureBytes(*Values));
    TestTrue(TEXT("The current schema never repairs a missing mark binding"),
        Current.Status == ELDLocalSettingsLoadStatus::Corrupt && !Current.Settings && Current.RecoverablePreferences);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsItemKeysMigrationTest, "Lockdown.Rules.LocalSettingsItemKeysMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsItemKeysMigrationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit item-key fixture"));
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    TestFalse(TEXT("The registry has no equipment-active key"), Values->Bindings.Contains(TEXT("Item1")) || Values->Bindings.Contains(TEXT("Item2")));
    Values->PlayerName = TEXT("王小明");
    Values->bShowFPS = true;
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    Values->Bindings.Add(TEXT("Item1"), EKeys::One);
    Values->Bindings.Add(TEXT("Item2"), EKeys::Two);
    const auto Before = FixtureBytes(*Values, ItemKeysFixtureSchema, 0);
    const auto Migrated = Fixture.WriteLoad(Before);
    TestTrue(TEXT("A schema 16 file keeps every preference and current binding and drops exactly the 1/2 equipment keys"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->Valid()
        && !Migrated.Settings->Bindings.Contains(TEXT("Item1")) && !Migrated.Settings->Bindings.Contains(TEXT("Item2"))
        && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Migrated.Settings->bShowFPS
        && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Message.Contains(TEXT("装备主动 1/2")));
    TArray<uint8> After;
    TestTrue(TEXT("Loading the schema 16 file does not rewrite it"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
    TestTrue(TEXT("The migrated values are dirty until the next verified save"),
        Migrated.Settings && Migrated.Settings->IsDirty() && Migrated.Settings->SaveLocalSettings().IsSaved());
    uint32 SavedSchema = 0;
    TestTrue(TEXT("The verified replacement declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Saved = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The saved file loads without the retired keys"),
        Saved.Status == ELDLocalSettingsLoadStatus::Loaded && Saved.Settings && !Saved.Settings->Bindings.Contains(TEXT("Item1"))
        && Saved.Settings->Key(TEXT("Skill1")) == EKeys::F6);

    // The current schema never accepts the retired keys: they are unknown actions there.
    const auto Current = Fixture.WriteLoad(FixtureBytes(*Values));
    TestTrue(TEXT("The current schema refuses the retired equipment keys with recovery"),
        Current.Status == ELDLocalSettingsLoadStatus::Corrupt && !Current.Settings && Current.RecoverablePreferences
        && Current.Message.Contains(TEXT("Item1")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsSkillEMigrationTest, "Lockdown.Rules.LocalSettingsSkillEMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsSkillEMigrationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto Write = [&](const TArray<uint8>& Bytes)
    { return TestTrue(TEXT("Write explicit third-active fixture"), FFileHelper::SaveArrayToFile(Bytes, *Fixture.Storage.Filename())); };
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->Bindings.Remove(TEXT("SkillE"));
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    Values->PlayerName = TEXT("王小明");
    Values->bQuickCast = true;
    Values->bAutoAttackAfterCast = false;
    Values->bShowFPS = true;

    const TArray<uint8> Before = FixtureBytes(*Values, SkillElessFixtureSchema, 0);
    if (!Write(Before)) { return false; }
    const auto Migrated = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    if (!TestTrue(TEXT("Schema 18 adds E without losing saved bindings or the disabled auto attack preference"),
        Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings && Migrated.Settings->Valid()
        && Migrated.Settings->Key(TEXT("SkillE")) == EKeys::E && Migrated.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && !Migrated.Settings->GetAutoAttackAfterCast() && Migrated.Settings->GetQuickCast() && Migrated.Settings->bShowFPS
        && Migrated.Settings->PlayerName.Equals(TEXT("王小明"), ESearchCase::CaseSensitive)
        && Migrated.Settings->IsDirty() && Migrated.Message.Contains(TEXT("“角色主动 E”键使用默认值"))
        && !Migrated.Message.Contains(TEXT("施法后自动攻击默认开启")))) { return false; }
    TArray<uint8> After;
    TestTrue(TEXT("Loading schema 18 does not rewrite it"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
    TestTrue(TEXT("The migrated settings save with verification"), Migrated.Settings->SaveLocalSettings().IsSaved());
    uint32 SavedSchema = 0;
    TestTrue(TEXT("The verified file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Saved = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The saved settings restore E, the custom binding and the disabled auto attack"),
        Saved.Status == ELDLocalSettingsLoadStatus::Loaded && Saved.Settings
        && Saved.Settings->Key(TEXT("SkillE")) == EKeys::E && Saved.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && !Saved.Settings->GetAutoAttackAfterCast());

    Values->Bindings.Add(TEXT("SkillE"), EKeys::F7);
    Write(FixtureBytes(*Values, SkillElessFixtureSchema, 0));
    const auto AlreadyBound = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("An existing schema 18 third-active binding is preserved"),
        AlreadyBound.Status == ELDLocalSettingsLoadStatus::Migrated && AlreadyBound.Settings
        && AlreadyBound.Settings->Key(TEXT("SkillE")) == EKeys::F7 && !AlreadyBound.Settings->GetAutoAttackAfterCast());

    Values->Bindings.Remove(TEXT("SkillE"));
    Values->Bindings.Add(TEXT("Skill1"), EKeys::E);
    const TArray<uint8> TakenBefore = FixtureBytes(*Values, SkillElessFixtureSchema, 0);
    Write(TakenBefore);
    const auto Taken = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A schema 18 binding already using E is refused without stealing it"),
        Taken.Status == ELDLocalSettingsLoadStatus::Corrupt && !Taken.Settings && Taken.RecoverablePreferences
        && !Taken.RecoverablePreferences->GetAutoAttackAfterCast() && Taken.Message.Contains(TEXT("SkillE")));
    After.Reset();
    TestTrue(TEXT("A conflicting old file stays unchanged"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && After == TakenBefore);

    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    Write(FixtureBytes(*Values, AutoAttacklessFixtureSchema, 0));
    const auto Older = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 17 adds E and defaults its absent auto attack preference on"),
        Older.Status == ELDLocalSettingsLoadStatus::Migrated && Older.Settings
        && Older.Settings->Key(TEXT("SkillE")) == EKeys::E && Older.Settings->GetAutoAttackAfterCast());

    Values->Bindings.Add(TEXT("Item1"), EKeys::E);
    Values->Bindings.Add(TEXT("Item2"), EKeys::Two);
    Write(FixtureBytes(*Values, ItemKeysFixtureSchema, 0));
    const auto RetiredKey = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A retired binding releases E before the third-active default is added"),
        RetiredKey.Status == ELDLocalSettingsLoadStatus::Migrated && RetiredKey.Settings
        && RetiredKey.Settings->Key(TEXT("SkillE")) == EKeys::E && RetiredKey.Settings->Key(TEXT("Skill1")) == EKeys::F6
        && !RetiredKey.Settings->Bindings.Contains(TEXT("Item1")) && !RetiredKey.Settings->Bindings.Contains(TEXT("Item2")));

    Values->Bindings.Remove(TEXT("Item1"));
    Values->Bindings.Remove(TEXT("Item2"));
    Write(FixtureBytes(*Values));
    const auto Current = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The current schema never repairs a missing third-active binding"),
        Current.Status == ELDLocalSettingsLoadStatus::Corrupt && !Current.Settings && Current.RecoverablePreferences);

    Values->ResetBindings();
    Values->Bindings.Remove(TEXT("Details"));
    Values->Bindings.Add(TEXT("Skill1"), EKeys::F6);
    Write(FixtureBytes(*Values, 20, 0));
    const auto DetailsDefault = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 20 adds hold-details on C without changing existing bindings"),
        DetailsDefault.Status == ELDLocalSettingsLoadStatus::Migrated && DetailsDefault.Settings
        && DetailsDefault.Settings->Key(TEXT("Details")) == EKeys::C && DetailsDefault.Settings->Key(TEXT("Skill1")) == EKeys::F6);
    Values->Bindings.Add(TEXT("Skill1"), EKeys::C);
    const TArray<uint8> OccupiedBefore = FixtureBytes(*Values, 20, 0);
    Write(OccupiedBefore);
    const auto DetailsFallback = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 20 preserves an existing C binding and assigns an unused details key"),
        DetailsFallback.Status == ELDLocalSettingsLoadStatus::Migrated && DetailsFallback.Settings
        && DetailsFallback.Settings->Key(TEXT("Skill1")) == EKeys::C && DetailsFallback.Settings->Key(TEXT("Details")) == EKeys::F10);
    After.Reset();
    TestTrue(TEXT("The original occupied-C settings remain intact until explicitly saved"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && After == OccupiedBefore);
    Values->Bindings.Add(TEXT("Skill2"), EKeys::F10);
    Values->Bindings.Add(TEXT("SkillE"), EKeys::F11);
    Values->Bindings.Add(TEXT("Dash"), EKeys::F12);
    Values->Bindings.Add(TEXT("Stop"), EKeys::F8);
    Values->Bindings.Add(TEXT("Mark"), EKeys::F7);
    Values->Bindings.Add(TEXT("Scoreboard"), EKeys::F6);
    Write(FixtureBytes(*Values, 20, 0));
    const auto DetailsManyOccupied = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Migration finds another unused details key when the first six fallbacks are occupied"),
        DetailsManyOccupied.Status == ELDLocalSettingsLoadStatus::Migrated && DetailsManyOccupied.Settings
        && DetailsManyOccupied.Settings->Key(TEXT("Details")) == EKeys::F5
        && DetailsManyOccupied.Settings->Key(TEXT("Skill1")) == EKeys::C
        && DetailsManyOccupied.Settings->Key(TEXT("Scoreboard")) == EKeys::F6);

    Values->ResetBindings();
    Values->Bindings.Remove(TEXT("Workshop"));
    const TArray<uint8> WorkshoplessFile = FixtureBytes(*Values, 22, 0);
    Write(WorkshoplessFile);
    const auto WorkshopDefault = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 22 adds the workshop key on B and keeps every other binding"),
        WorkshopDefault.Status == ELDLocalSettingsLoadStatus::Migrated && WorkshopDefault.Settings
        && WorkshopDefault.Settings->Key(TEXT("Workshop")) == EKeys::B && WorkshopDefault.Settings->Key(TEXT("Details")) == EKeys::C
        && !WorkshopDefault.Message.Contains(TEXT("降低战斗特效关闭")));
    TestTrue(TEXT("Schema 22 keeps its stored combat feedback preferences"),
        WorkshopDefault.Settings && WorkshopDefault.Settings->bReduceCombatEffects == Values->bReduceCombatEffects
        && WorkshopDefault.Settings->bCameraShake == Values->bCameraShake);
    After.Reset();
    TestTrue(TEXT("The schema 22 file is not rewritten by loading"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && After == WorkshoplessFile);
    Values->Bindings.Add(TEXT("Stop"), EKeys::B);
    Write(FixtureBytes(*Values, 22, 0));
    const auto WorkshopFallback = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 22 keeps an existing B binding and assigns an unused workshop key"),
        WorkshopFallback.Status == ELDLocalSettingsLoadStatus::Migrated && WorkshopFallback.Settings
        && WorkshopFallback.Settings->Key(TEXT("Stop")) == EKeys::B && WorkshopFallback.Settings->Key(TEXT("Workshop")) == EKeys::F10);

    Values->ResetBindings();
    Values->bColorblindMode = true;
    const TArray<uint8> ColorblindlessFile = FixtureBytes(*Values, ColorblindlessFixtureSchema, 0);
    Write(ColorblindlessFile);
    const auto ColorblindDefault = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 23 migrates to 24 with colorblind mode off by default and preserves bindings"),
        ColorblindDefault.Status == ELDLocalSettingsLoadStatus::Migrated && ColorblindDefault.Settings
        && !ColorblindDefault.Settings->bColorblindMode
        && ColorblindDefault.Settings->Key(TEXT("Workshop")) == EKeys::B);
    After.Reset();
    TestTrue(TEXT("The schema 23 file is not rewritten by loading"),
        FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && After == ColorblindlessFile);

    Values->ResetBindings();
    Values->Bindings.Add(TEXT("Attributes"), EKeys::P);
    Write(FixtureBytes(*Values, 26, 0));
    const auto AttributeKeyRetired = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 26 drops the retired P stat toggle and keeps the ring key on C"),
        AttributeKeyRetired.Status == ELDLocalSettingsLoadStatus::Migrated && AttributeKeyRetired.Settings
        && !AttributeKeyRetired.Settings->Bindings.Contains(TEXT("Attributes"))
        && AttributeKeyRetired.Settings->Key(TEXT("Details")) == EKeys::C
        && AttributeKeyRetired.Message.Contains(TEXT("属性切换键已移除")));

    Values->ResetBindings();
    Values->SfxVolume = .5f;
    Values->AmbienceVolume = .2f;
    Write(FixtureBytes(*Values, AmbiencelessFixtureSchema, 0));
    const auto AmbienceDefault = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 27 migrates with the ambience volume at 100% and keeps the other volumes"),
        AmbienceDefault.Status == ELDLocalSettingsLoadStatus::Migrated && AmbienceDefault.Settings
        && AmbienceDefault.Settings->AmbienceVolume == 1.f && AmbienceDefault.Settings->SfxVolume == .5f
        && AmbienceDefault.Message.Contains(TEXT("环境音量使用默认值 100%")));

    // Schema 28 predates the rebindable number keys: they take 1/2/3, Alt+1/2/3 and Shift+1..5; a default already held in
    // its chord moves that one key to the first free one.
    Values->ResetBindings();
    for (TConstArrayView<FName> Group : { LDControlActions::Picks(), LDControlActions::QuickPicks(), LDControlActions::Spawns() })
    { for (const FName& Action : Group) { Values->Bindings.Remove(Action); } }
    Values->Bindings.Add(TEXT("Stop"), EKeys::One);
    Write(FixtureBytes(*Values, 28, 0));
    const auto NumberKeys = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 28 migrates with the number keys added"),
        NumberKeys.Status == ELDLocalSettingsLoadStatus::Migrated && NumberKeys.Settings
        && NumberKeys.Settings->Key(TEXT("Stop")) == EKeys::One && NumberKeys.Settings->Key(TEXT("Pick1")) == EKeys::Four
        && NumberKeys.Settings->Key(TEXT("Pick2")) == EKeys::Two && NumberKeys.Settings->Key(TEXT("QuickPick1")) == EKeys::One
        && NumberKeys.Settings->Key(TEXT("Spawn1")) == EKeys::One && NumberKeys.Settings->Key(TEXT("Spawn5")) == EKeys::Five);

    // Older actions on a digit and its numpad twin stay valid; an added number key steps past a held numpad twin.
    Values->ResetBindings();
    for (TConstArrayView<FName> Group : { LDControlActions::Picks(), LDControlActions::QuickPicks(), LDControlActions::Spawns() })
    { for (const FName& Action : Group) { Values->Bindings.Remove(Action); } }
    Values->Bindings.Add(TEXT("Stop"), EKeys::Seven);
    Values->Bindings.Add(TEXT("Follow"), EKeys::NumPadSeven);
    Values->Bindings.Add(TEXT("Mark"), EKeys::NumPadOne);
    Write(FixtureBytes(*Values, 28, 0));
    const auto TwinKeys = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("A legacy digit and numpad pair migrates, and the first pick avoids the held numpad 1"),
        TwinKeys.Status == ELDLocalSettingsLoadStatus::Migrated && TwinKeys.Settings
        && TwinKeys.Settings->Key(TEXT("Follow")) == EKeys::NumPadSeven && TwinKeys.Settings->Key(TEXT("Pick1")) != EKeys::One
        && TwinKeys.Settings->Valid());
    if (TwinKeys.Settings)
    {
        FString RebindError;
        const FKey PickBefore = TwinKeys.Settings->Key(TEXT("Pick1"));
        TestFalse(TEXT("A number key clashing with a digit and its numpad twin is refused, not half swapped"),
            TwinKeys.Settings->Rebind(TEXT("Pick1"), EKeys::Seven, RebindError));
        TestTrue(TEXT("The refused rebind changes nothing"), TwinKeys.Settings->Key(TEXT("Pick1")) == PickBefore
            && TwinKeys.Settings->Key(TEXT("Stop")) == EKeys::Seven && TwinKeys.Settings->Valid());
    }

    // P1-B: schema 29 predates the ground-overreach rule: it migrates with 智能分化 and keeps everything else; the current schema
    // keeps a chosen rule, and a stored value outside the three is a corrupt file.
    Values->ResetBindings();
    Values->GroundOverreach = ELDGroundOverreach::ApproachAll;
    Values->SfxVolume = .4f;
    Write(FixtureBytes(*Values, OverreachlessFixtureSchema, 0));
    const auto OverreachDefault = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 29 migrates with the smart overreach rule and keeps the other preferences"),
        OverreachDefault.Status == ELDLocalSettingsLoadStatus::Migrated && OverreachDefault.Settings
        && OverreachDefault.Settings->GetGroundOverreach() == ELDGroundOverreach::Smart && OverreachDefault.Settings->SfxVolume == .4f
        && OverreachDefault.Message.Contains(TEXT("智能分化")));
    Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0));
    const auto OverreachKept = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The current schema keeps the chosen overreach rule"),
        OverreachKept.Status == ELDLocalSettingsLoadStatus::Loaded && OverreachKept.Settings
        && OverreachKept.Settings->GetGroundOverreach() == ELDGroundOverreach::ApproachAll);
    Values->GroundOverreach = ELDGroundOverreach::Count;
    Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0));
    TestTrue(TEXT("An unknown stored overreach rule is a corrupt file"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    Values->GroundOverreach = ELDGroundOverreach::Smart;
    return true;
}

// P4-C Build Pin C1: schema 30 migrates with no pin; the current schema round-trips a pin through a verified save; a malformed
// stored pin is a corrupt file; restoring defaults keeps the pin.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsBuildPinTest, "Lockdown.Rules.LocalSettingsBuildPin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsBuildPinTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit build pin fixture"));
    auto* Values = ULDControlSettings::CreateSessionSettings(FLDLocalSettingsStorage::Automation(FGuid::NewGuid()));
    Values->SfxVolume = .3f;
    const auto Pinless = Fixture.WriteLoad(FixtureBytes(*Values, PinlessFixtureSchema, 0));
    TestTrue(TEXT("Schema 30 migrates without a pin and keeps the other preferences"),
        Pinless.Status == ELDLocalSettingsLoadStatus::Migrated && Pinless.Settings && !Pinless.Settings->GetBuildPin().IsSet()
        && Pinless.Settings->SfxVolume == .3f && Pinless.Message.Contains(TEXT("构筑路标")));

    FLDBuildPin Pin;
    TestTrue(TEXT("A street template makes a pin from card ids alone"), LDBuildPin::FromTemplate(0, nullptr, Pin) && Pin.IsSet()
        && Pin.Source == TEXT("template:stat_physique") && Pin.Find(TEXT("build_wall")) && Pin.Find(TEXT("build_wall"))->Slot == 1);
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    FString Error;
    TestTrue(TEXT("The pin applies to the running settings"), Applied->SetAppliedBuildPin(Pin, Error) && Applied->GetBuildPin() == Pin);
    TestTrue(TEXT("The pinned settings save and verify"), Applied->SaveLocalSettings().IsSaved());
    uint32 SavedSchema = 0;
    TestTrue(TEXT("The saved file declares the current schema"),
        FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The pin round-trips through the local file"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->GetBuildPin() == Pin);
    if (Loaded.Settings)
    {
        Loaded.Settings->ResetLocalDefaults();
        TestTrue(TEXT("Restoring every preference group keeps the pin"), Loaded.Settings->GetBuildPin() == Pin);
        ULDControlSettings* Draft = Loaded.Settings->CreateDraft();
        TestTrue(TEXT("A settings draft carries no pin, and applying it keeps the live pin"), !Draft->GetBuildPin().IsSet()
            && Loaded.Settings->ApplyLocalSettings(*Draft, Error) && Loaded.Settings->GetBuildPin() == Pin);
        TestTrue(TEXT("An empty pin clears it"), Loaded.Settings->SetAppliedBuildPin(FLDBuildPin(), Error) && !Loaded.Settings->GetBuildPin().IsSet());
    }

    FLDBuildPin Bad = Pin;
    const FLDBuildPinCard Repeated = Bad.Cards[0];
    Bad.Cards.Add(Repeated);
    TestFalse(TEXT("A pin naming a card twice is refused"), Applied->SetAppliedBuildPin(Bad, Error));
    Bad = Pin;
    Bad.Cards[0].Slot = LDBuildPin::BodySlot + 1;
    TestFalse(TEXT("A pin slot past the body is refused"), Applied->SetAppliedBuildPin(Bad, Error));
    TestTrue(TEXT("A refused pin leaves the applied one"), Applied->GetBuildPin() == Pin);
    Values->BuildPin = Bad;
    Fixture.Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0));
    TestTrue(TEXT("A stored pin with an unknown slot is a corrupt file"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    Values->BuildPin = Pin;
    Values->BuildPin.Name.Reset();
    Fixture.Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0));
    TestTrue(TEXT("A stored pin without its name is a corrupt file"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    return true;
}

// The interface size: schema 31 migrates at 100 %; the current schema round-trips it; a size out of range is refused before
// it is applied and is a corrupt file when stored; restoring the interface page's defaults restores it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsInterfaceScaleTest, "Lockdown.Rules.LocalSettingsInterfaceScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsInterfaceScaleTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this, TEXT("Write explicit interface size fixture"));
    auto* Values = ULDControlSettings::CreateSessionSettings(FLDLocalSettingsStorage::Automation(FGuid::NewGuid()));
    Values->SfxVolume = .3f;
    Values->InterfaceScale = .9f;
    const auto Scaleless = Fixture.WriteLoad(FixtureBytes(*Values, ScalelessFixtureSchema, 0));
    TestTrue(TEXT("Schema 31 migrates at 100 % and keeps the other preferences"),
        Scaleless.Status == ELDLocalSettingsLoadStatus::Migrated && Scaleless.Settings && Scaleless.Settings->InterfaceScale == 1.f
        && Scaleless.Settings->SfxVolume == .3f && Scaleless.Message.Contains(TEXT("界面大小")));

    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    FString Error;
    auto* Draft = Applied->CreateDraft();
    Draft->InterfaceScale = .8f;
    TestTrue(TEXT("The smallest size applies"), Applied->ApplyLocalSettings(*Draft, Error) && Applied->InterfaceScale == .8f);
    TestTrue(TEXT("The size saves and verifies"), Applied->SaveLocalSettings().IsSaved());
    const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The size round-trips through the local file"),
        Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->InterfaceScale == .8f);
    for (const float Bad : { .5f, 1.5f, std::numeric_limits<float>::quiet_NaN() })
    {
        Draft->InterfaceScale = Bad;
        TestFalse(TEXT("A size out of range is refused"), Applied->ApplyLocalSettings(*Draft, Error));
    }
    TestEqual(TEXT("A refused size leaves the applied one"), Applied->InterfaceScale, .8f);
    Applied->ResetPreferenceGroup(ELDPreferenceGroup::Interface);
    TestEqual(TEXT("The interface page's defaults restore 100 %"), Applied->InterfaceScale, 1.f);
    Values->InterfaceScale = 3.f;
    Fixture.Write(FixtureBytes(*Values, ULDControlSettings::CurrentSchema, 0));
    TestTrue(TEXT("A stored size out of range is a corrupt file"),
        ULDControlSettings::LoadLocalSettings(Fixture.Storage).Status == ELDLocalSettingsLoadStatus::Corrupt);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalContextualKeysTest, "Lockdown.Rules.LocalContextualNumberKeys",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalContextualKeysTest::RunTest(const FString& Parameters)
{
    auto* Settings = ULDControlSettings::CreateSessionSettings(FLDLocalSettingsStorage::Automation(FGuid::NewGuid()));
    TestTrue(TEXT("Defaults: 1/2/3 pick, Alt+1/2/3 quick pick, Shift+1..5 spawn"),
        Settings->SlotOf(LDControlActions::Picks(), EKeys::Two) == 1 && Settings->SlotOf(LDControlActions::QuickPicks(), EKeys::Three) == 2
        && Settings->SlotOf(LDControlActions::Spawns(), EKeys::Five) == 4 && Settings->SlotOf(LDControlActions::Picks(), EKeys::Four) == INDEX_NONE);
    TestEqual(TEXT("A bound digit also answers to its numpad twin"), Settings->SlotOf(LDControlActions::Picks(), EKeys::NumPadOne), 0);
    TestEqual(TEXT("A chord action's label carries its modifier"), Settings->Label(TEXT("Spawn2")), FString(TEXT("Shift+2")));
    TestEqual(TEXT("The death guide names the three field spawn keys"),
        Settings->SlotsLabel(LDControlActions::Spawns().Left(3)), FString(TEXT("Shift+1/2/3")));
    TestTrue(TEXT("The default death guide text is unchanged"),
        LDTerms::GuideFieldDeath(TEXT("B"), false, Settings->SlotsLabel(LDControlActions::Spawns().Left(3))) == LDTerms::GuideFieldDeath(TEXT("B")));
    FString Error;
    TestTrue(TEXT("A pick key rebinds"), Settings->Rebind(TEXT("Pick1"), EKeys::Z, Error));
    TestTrue(TEXT("The pick follows its key and the quick pick keeps its own"),
        Settings->SlotOf(LDControlActions::Picks(), EKeys::Z) == 0 && Settings->SlotOf(LDControlActions::Picks(), EKeys::One) == INDEX_NONE
        && Settings->Key(TEXT("QuickPick1")) == EKeys::One && Settings->Valid());
    FString Swapped;
    TestTrue(TEXT("A spawn key taken within its chord swaps"), Settings->Rebind(TEXT("Spawn1"), EKeys::Two, Error, &Swapped)
        && Settings->Key(TEXT("Spawn2")) == EKeys::One && Settings->Key(TEXT("Pick2")) == EKeys::Two && !Swapped.IsEmpty());
    TestFalse(TEXT("A chord action refuses a modifier key"), Settings->Rebind(TEXT("QuickPick1"), EKeys::LeftAlt, Error));
    TestFalse(TEXT("A chord action refuses a mouse button"), Settings->Rebind(TEXT("Spawn3"), EKeys::ThumbMouseButton, Error));
    Settings->ResetBindings();
    TestEqual(TEXT("Restoring defaults brings 1 back to the first pick"), Settings->SlotOf(LDControlActions::Picks(), EKeys::One), 0);
    // A numpad key whose top-row twin another action holds is the same press: it swaps, never a binding that cannot fire.
    TestTrue(TEXT("A numpad twin of a held digit swaps"), Settings->Rebind(TEXT("Pick2"), EKeys::NumPadOne, Error, &Swapped)
        && Settings->Key(TEXT("Pick1")) == EKeys::Two && Settings->SlotOf(LDControlActions::Picks(), EKeys::NumPadOne) == 1 && Settings->Valid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsCameraZoomTest, "Lockdown.Rules.LocalSettingsCameraZoom",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsCameraZoomTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto* Applied = ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    const auto* Character = GetDefault<ALDCharacter>();
    TestEqual(TEXT("The current local settings schema is explicit"), ULDControlSettings::CurrentSchema, 34);
    TestEqual(TEXT("A new player starts at the approved 2250 cm"), Applied->Zoom, 2250.f);
    TestEqual(TEXT("The native body uses the same default arm"), Character->CameraArm->TargetArmLength, Applied->Zoom);
    TestEqual(TEXT("The FOV remains 55 degrees"), Character->Camera->FieldOfView, 55.f);
    TestTrue(TEXT("The fixed camera direction is unchanged"),
        Character->CameraArm->GetRelativeRotation().Equals(FRotator(-62.f, -90.f, 0.f)));
    TestEqual(TEXT("One zoom step remains 80 cm"), ALDCharacter::ZoomedArmLength(2250.f, 1.f), 2170.f);
    TestEqual(TEXT("Zoom out clamps at 2400 cm"), ALDCharacter::ZoomedArmLength(2350.f, -1.f), 2400.f);
    TestEqual(TEXT("Zoom in clamps at 1300 cm"), ALDCharacter::ZoomedArmLength(1340.f, 1.f), 1300.f);
    const FVector Centre(200.f, -300.f, 0.f);
    const FVector Focus = Centre + Character->CameraArm->TargetOffset;
    for (const float Zoom : {LDCamera::MinArmLength, LDCamera::DefaultArmLength, LDCamera::MaxArmLength})
    {
        const FVector OldOffset = -Character->CameraArm->GetRelativeRotation().Vector() * (Zoom * 1.2f);
        const FVector NewOffset = ALDCharacter::DefaultArmCameraPose(Centre, Zoom).GetLocation() - Focus;
        TestTrue(TEXT("Every zoom preserves its direction at 70% of the old height"), NewOffset.Equals(OldOffset * .7f, .001));
    }
    TestTrue(TEXT("The waiting camera pose uses the same arm geometry"),
        ALDCharacter::DefaultArmCameraPose(Centre, 2250.f).GetLocation().Equals(
            Centre + Character->CameraArm->TargetOffset - Character->CameraArm->GetRelativeRotation().Vector() * (2250.f * LDCamera::ArmScale)));

    FString Error;
    for (const float Zoom : { 1300.f, 2250.f, 2400.f })
    {
        TestTrue(TEXT("An approved arm endpoint or default can apply"), Applied->SetAppliedZoom(Zoom, Error));
        TestTrue(TEXT("The current arm value saves with readback"), Applied->SaveLocalSettings().IsSaved());
        const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
        TestTrue(TEXT("Current schema restores the exact arm value"),
            Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->Zoom == Zoom);
    }
    for (const float Bad : { 1299.f, 2401.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
    {
        TestFalse(TEXT("Invalid applied zoom is refused"), Applied->SetAppliedZoom(Bad, Error));
        TestEqual(TEXT("A refused zoom leaves the applied value unchanged"), Applied->Zoom, 2400.f);
        auto* InvalidDraft = Applied->CreateDraft();
        InvalidDraft->Zoom = Bad;
        TestFalse(TEXT("Invalid zoom is also refused through the draft path"), Applied->ApplyLocalSettings(*InvalidDraft, Error));
    }
    auto* Preferences = Applied->CreateDraft();
    Preferences->Zoom = 1550.f;
    Preferences->PlayerName = TEXT("镜头玩家");
    Preferences->bEdgePan = false;
    Preferences->bStartFollowing = false;
    Preferences->TextScale = 1.25f;
    Preferences->MasterVolume = .4f;
    Preferences->CameraPanCmPerSec = 2700.f;
    Preferences->MinimapOrientation = ELDMinimapOrientation::North;
    Preferences->bQuickCast = true;
    TestTrue(TEXT("A personalized binding is accepted"), Preferences->Rebind(TEXT("Skill1"), EKeys::F6, Error));
    TestTrue(TEXT("Personal preferences apply"), Applied->ApplyLocalSettings(*Preferences, Error));
    auto* Recommended = Applied->CreateDraft();
    Recommended->UseRecommendedCameraZoom();
    TestEqual(TEXT("The recommendation stays a draft until confirmed"), Applied->Zoom, 1550.f);
    TestTrue(TEXT("The recommendation uses the ordinary explicit apply path"), Applied->ApplyLocalSettings(*Recommended, Error));
    TestTrue(TEXT("Adopting the recommendation changes zoom only"),
        Applied->Zoom == 2250.f && Applied->PlayerName == Preferences->PlayerName
        && Applied->Bindings.OrderIndependentCompareEqual(Preferences->Bindings)
        && Applied->bEdgePan == Preferences->bEdgePan && Applied->bStartFollowing == Preferences->bStartFollowing
        && Applied->TextScale == Preferences->TextScale && Applied->MasterVolume == Preferences->MasterVolume
        && Applied->CameraPanCmPerSec == Preferences->CameraPanCmPerSec
        && Applied->MinimapOrientation == Preferences->MinimapOrientation && Applied->bQuickCast == Preferences->bQuickCast);
    TestTrue(TEXT("The adopted recommendation saves"), Applied->SaveLocalSettings().IsSaved());
    const auto Adopted = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("The adopted recommendation survives a restart"), Adopted.Settings && Adopted.Settings->Zoom == 2250.f
        && Adopted.Settings->Key(TEXT("Skill1")) == EKeys::F6 && Adopted.Settings->PlayerName == Preferences->PlayerName);
    Applied->ResetLocalDefaults();
    TestEqual(TEXT("Restore defaults also uses the approved camera baseline"), Applied->Zoom, 2250.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsZoomMigrationTest, "Lockdown.Rules.LocalSettingsZoomMigration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsZoomMigrationTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto* Values = NewObject<ULDControlSettings>();
    Values->ResetBindings();
    Values->PlayerName = TEXT("原偏好");
    Values->MasterVolume = .35f;
    Values->CameraPanCmPerSec = 2400.f;
    Values->MinimapOrientation = ELDMinimapOrientation::Facing;
    Values->TextScale = 1.25f;
    Values->bQuickCast = true;
    Values->bStartFollowing = false;
    FString Error;
    TestTrue(TEXT("A custom old binding is legal"), Values->Rebind(TEXT("Skill1"), EKeys::F6, Error));
    auto Write = [&](const TArray<uint8>& Bytes)
    { return TestTrue(TEXT("Write an isolated old-format file"), FFileHelper::SaveArrayToFile(Bytes, *Fixture.Storage.Filename())); };
    for (const uint32 Schema : { NamelessFixtureSchema, VolumelessFixtureSchema, PanlessFixtureSchema,
        OrientationlessFixtureSchema, QuickCastlessFixtureSchema, DashlessFixtureSchema, PreviousZoomFixtureSchema, NearZoomFixtureSchema })
    {
        const bool NearZoom = Schema == NearZoomFixtureSchema;
        TArray<float> Kept = { 1400.f, 1550.f, 1700.f };
        if (NearZoom) { Kept.Append({ 1850.f, 1900.f }); }
        for (const float Zoom : { 1100.f, 1299.f })
        {
            Values->Zoom = Zoom;
            if (!Write(FixtureBytes(*Values, Schema, 0))) { return false; }
            const auto Raised = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
            TestTrue(TEXT("An old zoom below the current minimum is raised to 1300 cm and reported"),
                Raised.Status == ELDLocalSettingsLoadStatus::Migrated && Raised.Settings && Raised.Settings->Zoom == 1300.f
                && Raised.Settings->IsDirty() && Raised.Message.Contains(TEXT("\u5df2\u8c03\u6574\u4e3a 13.0 \u7c73"))
                && Raised.Message.Contains(TEXT("22.5 \u7c73")));
        }
        for (const float Zoom : Kept)
        {
            Values->Zoom = Zoom;
            const auto Before = FixtureBytes(*Values, Schema, 0);
            if (!Write(Before)) { return false; }
            const auto Migrated = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
            if (!TestTrue(TEXT("Every supported old schema preserves its exact valid zoom, including the old default"),
                Migrated.Status == ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings
                && Migrated.Settings->Zoom == Zoom && Migrated.Settings->IsDirty()
                && Migrated.Message.Contains(TEXT("原样保留")))) { return false; }
            TArray<uint8> After;
            TestTrue(TEXT("Loading an old schema does not rewrite it"),
                FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
            TestTrue(TEXT("The current schema can save the preserved zoom"), Migrated.Settings->SaveLocalSettings().IsSaved());
            uint32 SavedSchema = 0;
            TestTrue(TEXT("The verified replacement explicitly declares the current schema"),
                FixtureFileSchema(Fixture.Storage.Filename(), SavedSchema) && SavedSchema == uint32(ULDControlSettings::CurrentSchema));
            const auto Loaded = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
            TestTrue(TEXT("Migration preserves the exact zoom and custom binding after restart"),
                Loaded.Status == ELDLocalSettingsLoadStatus::Loaded && Loaded.Settings && Loaded.Settings->Zoom == Zoom
                && Loaded.Settings->Key(TEXT("Skill1")) == EKeys::F6 && !Loaded.Settings->bEdgePan
                && !Loaded.Settings->bStartFollowing && Loaded.Settings->TextScale == 1.25f);
            if (Schema >= PreviousZoomFixtureSchema)
            {
                TestTrue(TEXT("Schemas 11 and 12 retain every other stored preference"),
                    Loaded.Settings && Loaded.Settings->PlayerName == Values->PlayerName
                    && Loaded.Settings->MasterVolume == Values->MasterVolume
                    && Loaded.Settings->CameraPanCmPerSec == Values->CameraPanCmPerSec
                    && Loaded.Settings->MinimapOrientation == Values->MinimapOrientation && Loaded.Settings->bQuickCast);
            }
        }
        for (const float Bad : { 1099.f, NearZoom ? 1901.f : 1701.f, NearZoom ? 2250.f : 1850.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
        {
            Values->Zoom = Bad;
            const auto Before = FixtureBytes(*Values, Schema);
            if (!Write(Before)) { return false; }
            const auto Rejected = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
            TestTrue(TEXT("New range values cannot legitimize an invalid old-format zoom"),
                Rejected.Status == ELDLocalSettingsLoadStatus::Corrupt && !Rejected.Settings && !Rejected.RecoverablePreferences);
            TArray<uint8> After;
            TestTrue(TEXT("Refusal leaves the old file untouched"),
                FFileHelper::LoadFileToArray(After, *Fixture.Storage.Filename()) && Before == After);
        }
    }
    Values->Zoom = 1400.f;
    Values->Bindings.Remove(TEXT("Dash"));
    Write(FixtureBytes(*Values, PreviousZoomFixtureSchema));
    const auto MissingDash = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 11 never repairs a missing required dash binding as if it predated the dash"),
        MissingDash.Status == ELDLocalSettingsLoadStatus::Corrupt && !MissingDash.Settings && MissingDash.RecoverablePreferences);
    Write(RetiredRegistryBytes(Values->Bindings, 1.f, 1850.f, true));
    const auto Retired = ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Schema 4 recovery also enforces its original zoom range"),
        Retired.Status == ELDLocalSettingsLoadStatus::UnsupportedSchema && !Retired.RecoverablePreferences);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalDiagnosticsTest,"Lockdown.Rules.LocalSettingsDiagnostics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalDiagnosticsTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto* Applied=ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    TestTrue(TEXT("Diagnostics are opt-in"),!Applied->bShowNetworkDiagnostics && !Applied->bShowFPS);
    FString Error;
    for (const bool Network : {true,false})
    {
        for (const bool FPS : {true,false})
        {
            auto* Draft=Applied->CreateDraft();
            Draft->bShowNetworkDiagnostics=Network;
            Draft->bShowFPS=FPS;
            TestTrue(TEXT("Independent toggles apply through ordinary settings"),Applied->ApplyLocalSettings(*Draft,Error));
            TestTrue(TEXT("Diagnostics persist with verified readback"),Applied->SaveLocalSettings().IsSaved());
            const auto Loaded=ULDControlSettings::LoadLocalSettings(Fixture.Storage);
            TestTrue(TEXT("Both toggles survive restart independently"),Loaded.Status==ELDLocalSettingsLoadStatus::Loaded
                && Loaded.Settings && Loaded.Settings->bShowNetworkDiagnostics==Network && Loaded.Settings->bShowFPS==FPS);
        }
    }
    auto* Old=Applied->CreateDraft();
    Old->Zoom=2250;
    Old->PlayerName=TEXT("NetworkPlayer");
    Old->bQuickCast=true;
    TestTrue(TEXT("Write a schema 14 fixture"),FFileHelper::SaveArrayToFile(
        FixtureBytes(*Old,DiagnosticslessFixtureSchema),*Fixture.Storage.Filename()));
    TArray<uint8> Before,After;
    FFileHelper::LoadFileToArray(Before,*Fixture.Storage.Filename());
    const auto Migrated=ULDControlSettings::LoadLocalSettings(Fixture.Storage);
    TestTrue(TEXT("Migration preserves preferences and defaults only the new toggles"),
        Migrated.Status==ELDLocalSettingsLoadStatus::Migrated && Migrated.Settings
        && Migrated.Settings->Zoom==2250 && Migrated.Settings->PlayerName==Old->PlayerName && Migrated.Settings->bQuickCast
        && !Migrated.Settings->bShowNetworkDiagnostics && !Migrated.Settings->bShowFPS && Migrated.Settings->IsDirty());
    TestTrue(TEXT("Migration leaves the original bytes intact"),FFileHelper::LoadFileToArray(After,*Fixture.Storage.Filename()) && Before==After);
    auto* Reset=Applied->CreateDraft();
    Reset->bShowNetworkDiagnostics=Reset->bShowFPS=true;
    Reset->ResetLocalDefaults();
    TestTrue(TEXT("Restore defaults disables both overlays"),!Reset->bShowNetworkDiagnostics && !Reset->bShowFPS);
    return true;
}

// The settings page restores one category at a time (VISION_AND_UI settings page): each preference group restores exactly its own
// fields, never the player name, and the four groups together are the complete local defaults.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLocalSettingsPreferenceGroupsTest,"Lockdown.Rules.LocalSettingsPreferenceGroups",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLocalSettingsPreferenceGroupsTest::RunTest(const FString& Parameters)
{
    FLocalSettingsFixture Fixture(*this);
    auto* Applied=ULDControlSettings::CreateSessionSettings(Fixture.Storage);
    const auto* Defaults=GetDefault<ULDControlSettings>();
    const FLDControlBinding* Stop=ULDControlSettings::Definitions().FindByPredicate([](const FLDControlBinding& B){return B.Action==TEXT("Stop");});
    if(!TestNotNull(TEXT("The registry has a Stop action"),Stop)){return false;}
    // Every preference away from its default, with a name no reset may clear.
    auto Changed=[&]()
    {
        auto* Draft=Applied->CreateDraft();
        FString Error;
        TestTrue(TEXT("Rebind Stop away from its default"),Draft->Rebind(TEXT("Stop"),EKeys::K,Error));
        Draft->PlayerName=TEXT("GroupPlayer");
        Draft->MasterVolume=.35f;
        Draft->MusicVolume=.25f;
        Draft->bQuickCast=!Defaults->bQuickCast;
        Draft->bAutoAttackAfterCast=!Defaults->bAutoAttackAfterCast;
        Draft->Zoom=1500;
        Draft->bEdgePan=!Defaults->bEdgePan;
        Draft->bStartFollowing=!Defaults->bStartFollowing;
        Draft->CameraPanCmPerSec=2700;
        Draft->TextScale=1.25f;
        Draft->MinimapOrientation=ELDMinimapOrientation::North;
        Draft->bShowNetworkDiagnostics=!Defaults->bShowNetworkDiagnostics;
        Draft->bShowFPS=!Defaults->bShowFPS;
        TestTrue(TEXT("The changed fixture is a valid preference set"),Draft->ValidatePreferences(Error));
        return Draft;
    };
    auto AtDefaults=[&](const ULDControlSettings& S,ELDPreferenceGroup Group)
    {
        switch(Group)
        {
        case ELDPreferenceGroup::Audio: return S.MasterVolume==Defaults->MasterVolume&&S.MusicVolume==Defaults->MusicVolume;
        case ELDPreferenceGroup::Controls: return S.Key(TEXT("Stop"))==Stop->Key&&S.bQuickCast==Defaults->bQuickCast
            &&S.bAutoAttackAfterCast==Defaults->bAutoAttackAfterCast;
        case ELDPreferenceGroup::Camera: return S.Zoom==Defaults->Zoom&&S.bEdgePan==Defaults->bEdgePan
            &&S.bStartFollowing==Defaults->bStartFollowing&&S.CameraPanCmPerSec==Defaults->CameraPanCmPerSec;
        case ELDPreferenceGroup::Interface: return S.TextScale==Defaults->TextScale&&S.MinimapOrientation==Defaults->MinimapOrientation
            &&S.bShowNetworkDiagnostics==Defaults->bShowNetworkDiagnostics&&S.bShowFPS==Defaults->bShowFPS;
        }
        return false;
    };
    const ELDPreferenceGroup Groups[]={ELDPreferenceGroup::Audio,ELDPreferenceGroup::Controls,ELDPreferenceGroup::Camera,ELDPreferenceGroup::Interface};
    for(const ELDPreferenceGroup Group:Groups)
    {
        auto* Draft=Changed();
        for(const ELDPreferenceGroup Other:Groups)
        {TestFalse(TEXT("The fixture starts away from every group default"),AtDefaults(*Draft,Other));}
        Draft->ResetPreferenceGroup(Group);
        for(const ELDPreferenceGroup Other:Groups)
        {
            TestEqual(FString::Printf(TEXT("Resetting group %d restores group %d only"),int32(Group),int32(Other)),
                AtDefaults(*Draft,Other),Other==Group);
        }
        TestEqual(TEXT("A group reset never clears the player name"),Draft->PlayerName,FString(TEXT("GroupPlayer")));
        FString Error;
        TestTrue(TEXT("A restored group applies through ordinary settings"),Applied->ApplyLocalSettings(*Draft,Error));
        TestTrue(TEXT("The applied group persists with verified readback"),Applied->SaveLocalSettings().IsSaved());
    }
    auto* Groupwise=Changed();
    for(const ELDPreferenceGroup Group:Groups){Groupwise->ResetPreferenceGroup(Group);}
    auto* Complete=Changed();
    Complete->ResetLocalDefaults();
    TestTrue(TEXT("All four groups together are exactly the complete local defaults"),
        Groupwise->Bindings.OrderIndependentCompareEqual(Complete->Bindings)
        &&Groupwise->MasterVolume==Complete->MasterVolume&&Groupwise->MusicVolume==Complete->MusicVolume&&Groupwise->bQuickCast==Complete->bQuickCast
        &&Groupwise->bAutoAttackAfterCast==Complete->bAutoAttackAfterCast
        &&Groupwise->Zoom==Complete->Zoom&&Groupwise->bEdgePan==Complete->bEdgePan&&Groupwise->bStartFollowing==Complete->bStartFollowing
        &&Groupwise->CameraPanCmPerSec==Complete->CameraPanCmPerSec&&Groupwise->TextScale==Complete->TextScale
        &&Groupwise->MinimapOrientation==Complete->MinimapOrientation&&Groupwise->bShowNetworkDiagnostics==Complete->bShowNetworkDiagnostics
        &&Groupwise->bShowFPS==Complete->bShowFPS&&Groupwise->PlayerName==Complete->PlayerName);
    for(const ELDPreferenceGroup Group:Groups){TestTrue(TEXT("The complete reset leaves every group at its default"),AtDefaults(*Complete,Group));}
    return true;
}
#endif
