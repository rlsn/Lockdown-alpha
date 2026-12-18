#include "UI/LDControlSettings.h"
#include "Framework/LDCommandLiveness.h"
#include "UI/LDUIRoot.h"
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDInputMappingsTest,"Lockdown.Rules.ControlMappings",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDInputMappingsTest::RunTest(const FString& Parameters)
{
    const auto Storage=FLDLocalSettingsStorage::Automation(FGuid::NewGuid());
    const auto Initial=ULDControlSettings::LoadLocalSettings(Storage);
    auto* Settings=Initial.Settings;
    if(!TestNotNull(TEXT("Missing isolated preferences yield explicit current defaults"),Settings)){return false;}
    TestTrue(TEXT("First run is Missing, never Loaded"),Initial.Status==ELDLocalSettingsLoadStatus::Missing);
    Settings->ResetBindings();FString Error;
    TestTrue(TEXT("Default registry is complete and conflict free"),Settings->Valid());
    TestTrue(TEXT("Demo registry uses Q/W/E abilities and the D dash"),Settings->Key(TEXT("Skill1"))==EKeys::Q
        &&Settings->Key(TEXT("Skill2"))==EKeys::W&&Settings->Key(TEXT("SkillE"))==EKeys::E&&Settings->Key(TEXT("Dash"))==EKeys::D);
    TestTrue(TEXT("The dash can be rebound to a free key"),Settings->Rebind(TEXT("Dash"),EKeys::F,Error)&&Settings->Key(TEXT("Dash"))==EKeys::F&&Settings->Rebind(TEXT("Dash"),EKeys::D,Error));
    TestTrue(TEXT("Retired keys are absent; renamed and camera bindings remain"),!Settings->Bindings.Contains(TEXT("Context"))
        &&!Settings->Bindings.Contains(TEXT("Item1"))&&!Settings->Bindings.Contains(TEXT("Item2"))&&!Settings->Bindings.Contains(TEXT("Item3"))
        &&!Settings->Bindings.Contains(TEXT("Sprint"))&&!Settings->Bindings.Contains(TEXT("Help"))
        &&!Settings->Bindings.Contains(TEXT("Attributes"))&&Settings->Key(TEXT("AttackMove"))==EKeys::A&&Settings->Key(TEXT("Recenter"))==EKeys::SpaceBar);
    FString SwappedLabel;
    TestTrue(TEXT("Conflicting key automatically swaps bindings (#331)"),
        Settings->Rebind(TEXT("Skill1"),EKeys::W,Error,&SwappedLabel) && Settings->Key(TEXT("Skill1"))==EKeys::W
        && Settings->Key(TEXT("Skill2"))==EKeys::Q && !SwappedLabel.IsEmpty()
        && Settings->Rebind(TEXT("Skill1"),EKeys::Q,Error,&SwappedLabel) && Settings->Key(TEXT("Skill2"))==EKeys::W);
    TestFalse(TEXT("Global Escape cannot be taken by a world action"),Settings->Rebind(TEXT("Skill1"),EKeys::Escape,Error));
    TestFalse(TEXT("Back remains reserved"),Settings->Rebind(TEXT("Back"),EKeys::Z,Error));
    TestFalse(TEXT("Shift stays the fixed shift-queue modifier"),Settings->Rebind(TEXT("Skill1"),EKeys::LeftShift,Error)||Settings->Rebind(TEXT("Stop"),EKeys::RightShift,Error));
    TestFalse(TEXT("Wheel pulse cannot overlap zoom axis"),Settings->Rebind(TEXT("Skill1"),EKeys::MouseScrollUp,Error));
    TestTrue(TEXT("A free keyboard binding is accepted"),Settings->Rebind(TEXT("Skill1"),EKeys::Z,Error));
    TestEqual(TEXT("Displayed key derives from live registry"),Settings->Label(TEXT("Skill1")),EKeys::Z.GetDisplayName().ToString());
    Settings->Bindings.Add(TEXT("Context"),EKeys::F);
    TestFalse(TEXT("Unknown action in a raw map cannot resolve"),Settings->Key(TEXT("Context")).IsValid());
    TestTrue(TEXT("Unknown action is rejected, not stripped and saved"),Settings->SaveLocalSettings().Status==ELDLocalSettingsSaveStatus::Invalid);
    Settings->Bindings.Remove(TEXT("Context"));
    Settings->TextScale=1.25f;Settings->bEdgePan=false;TestTrue(TEXT("Local preferences save and read back"),Settings->SaveLocalSettings().IsSaved());
    const auto Reload=ULDControlSettings::LoadLocalSettings(Storage);
    const auto* Loaded=Reload.Settings;
    TestTrue(TEXT("Disk load is explicit Loaded"),Reload.Status==ELDLocalSettingsLoadStatus::Loaded);
    TestTrue(TEXT("Actual disk load preserves local mapping and preferences"),Loaded&&Loaded->Key(TEXT("Skill1"))==EKeys::Z&&Loaded->TextScale==1.25f&&!Loaded->bEdgePan);
    Settings->ResetBindings();TestTrue(TEXT("Reset restores keys without resetting other preferences"),Settings->Key(TEXT("Skill1"))==EKeys::Q&&Settings->TextScale==1.25f&&!Settings->bEdgePan);
    TestTrue(TEXT("Isolated preferences fixture is removed"),IFileManager::Get().Delete(*Storage.Filename(),false,false,true));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDIssuedLivenessTest,"Lockdown.Rules.IssuedCommandLiveness",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDIssuedLivenessTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("A351.8ms rendered frame gap is live"),LDCommandLiveness::Fresh(10.3518,10));
    TestTrue(TEXT("A transient one-second stall is live"),LDCommandLiveness::Fresh(11,10));
    TestTrue(TEXT("Before the two-second edge"),LDCommandLiveness::Fresh(11.9999,10));
    TestFalse(TEXT("Expiry is strict at two seconds"),LDCommandLiveness::Fresh(12,10));
    TestFalse(TEXT("Future heartbeat cannot extend liveness"),LDCommandLiveness::Fresh(10,11));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLobbyLineTest,"Lockdown.Rules.LobbyAnswerLine",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDLobbyLineTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("A fresh answer shows"),LDLobbyLine::Visible(0.,false,false));
    TestFalse(TEXT("An answer goes after its info time"),LDLobbyLine::Visible(LDLobbyLine::InfoSeconds,false,false));
    TestTrue(TEXT("A refusal outlasts an answer"),LDLobbyLine::RefusalSeconds>LDLobbyLine::InfoSeconds
        &&LDLobbyLine::Visible(LDLobbyLine::InfoSeconds,true,false));
    TestFalse(TEXT("A refusal goes after its own time"),LDLobbyLine::Visible(LDLobbyLine::RefusalSeconds,true,false));
    TestTrue(TEXT("A command still waiting keeps its line"),LDLobbyLine::Visible(1000.,false,true));
    TestFalse(TEXT("A negative age never shows"),LDLobbyLine::Visible(-1.,false,false));
    TestTrue(TEXT("A new serial marked refused is a refusal"),LDLobbyLine::Refused(4,5,5));
    TestFalse(TEXT("The pending line under the refused serial is no refusal"),LDLobbyLine::Refused(5,5,5));
    TestFalse(TEXT("A new serial that was answered is no refusal"),LDLobbyLine::Refused(5,6,5));
    TestFalse(TEXT("Serial 0 is never a refusal"),LDLobbyLine::Refused(1,0,0));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRoomAddressLineTest,"Lockdown.Rules.LobbyRoomAddress",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRoomAddressLineTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("The closed eye shows the masked address with its port"),LDRoomAddress::Shown(TEXT("192.168.1.23:7777"),false),
        FString(TEXT("***.***.***.***:7777")));
    TestEqual(TEXT("The open eye shows the full address and its room code"),LDRoomAddress::Shown(TEXT("192.168.1.23:7777"),true),
        FString(TEXT("192.168.1.23:7777 · FG-Q91H-819S")));
    TestEqual(TEXT("An address without a code shows alone when open"),LDRoomAddress::Shown(TEXT("localhost:7777"),true),
        FString(TEXT("localhost:7777")));
    return true;
}
#endif
