#include "Core/LDLog.h"
#include "Core/LDLogFile.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDPlaytestTrace.h"
#include "Misc/AutomationTest.h"
#include "UI/LDHUDModel.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlaytestLogFormatTest,"Lockdown.Rules.PlaytestLog.Format",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlaytestLogFormatTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("A plain token stays bare"),LDLog::Quote(TEXT("RoomFull")),FString(TEXT("RoomFull")));
    TestEqual(TEXT("A name without spaces stays bare, CJK included"),LDLog::Quote(TEXT("\u738b\u5c0f\u660e")),FString(TEXT("\u738b\u5c0f\u660e")));
    TestEqual(TEXT("A space quotes the value"),LDLog::Quote(TEXT("AI 1")),FString(TEXT("\"AI 1\"")));
    TestEqual(TEXT("A full-width or no-break space quotes the value too"),LDLog::Quote(TEXT("\u738b\u3000\u5c0f")),FString(TEXT("\"\u738b\u3000\u5c0f\"")));
    TestEqual(TEXT("A no-break space quotes the value"),LDLog::Quote(TEXT("a\u00a0b")),FString(TEXT("\"a\u00a0b\"")));
    TestEqual(TEXT("Quotes, backslashes and '=' are escaped inside quotes"),LDLog::Quote(TEXT("a\"b\\c=d")),FString(TEXT("\"a\\\"b\\\\c=d\"")));
    TestEqual(TEXT("A line break can never split a log line"),LDLog::Quote(TEXT("x\ny")),FString(TEXT("\"x\\ny\"")));
    TestEqual(TEXT("Empty is an explicit empty value"),LDLog::Quote(FString()),FString(TEXT("\"\"")));
    TestEqual(TEXT("P2 hundredths keep two decimals"),LDLog::P2(12345),FString(TEXT("123.45")));
    TestEqual(TEXT("Negative P2 below one point keeps its sign"),LDLog::P2(-5),FString(TEXT("-0.05")));
    TestEqual(TEXT("Zero P2"),LDLog::P2(0),FString(TEXT("0.00")));
    TestEqual(TEXT("The most negative P2 does not overflow"),LDLog::P2(MIN_int64),FString(TEXT("-92233720368547758.08")));
    TestEqual(TEXT("Positions are whole centimetres"),LDLog::Cm(FVector(10.4,-2.6,0.5)),FString(TEXT("10,-3,1")));
    const FGuid Id(1,2,3,4);
    TestEqual(TEXT("Ids use the 32-digit form of the other LD lines"),LDLog::Id(Id),Id.ToString(EGuidFormats::Digits));
    TestEqual(TEXT("A missing id is '-'"),LDLog::Id(FGuid()),FString(TEXT("-")));
    TestEqual(TEXT("Status ids read as stable words"),LDLog::StatusName(uint8(ELDDemoStatusId::Stun)),FString(TEXT("stun")));
    TestEqual(TEXT("Element statuses read as words too"),LDLog::StatusName(uint8(ELDDemoStatusId::Electrified)),FString(TEXT("electrified")));
    TestEqual(TEXT("The newest status reads as a word"),LDLog::StatusName(uint8(ELDDemoStatusId::Tethered)),FString(TEXT("tethered")));
    TestEqual(TEXT("An unknown status keeps its number"),LDLog::StatusName(200),FString(TEXT("200")));
    TestTrue(TEXT("An unknown status has no content id"),LDLog::StatusId(200)==nullptr);
    FLDCombatSourceRef Source;
    TestEqual(TEXT("A sourceless effect"),LDLog::Source(Source),FString(TEXT("none")));
    Source.Kind=ELDCombatSourceKind::Learned;
    Source.DefinitionId=TEXT("craft_q_directional");
    TestEqual(TEXT("A learned source names its ability"),LDLog::Source(Source),FString(TEXT("learned:craft_q_directional")));
    Source.Kind=ELDCombatSourceKind::Innate;
    Source.DefinitionId=TEXT("dash");
    TestEqual(TEXT("An innate source names its definition"),LDLog::Source(Source),FString(TEXT("innate:dash")));
    TestEqual(TEXT("Reflected enums read by name"),LDLog::EnumName(ELDKillCause::CampHigh),FString(TEXT("CampHigh")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlaytestLogRateLimitTest,"Lockdown.Rules.PlaytestLog.RateLimit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlaytestLogRateLimitTest::RunTest(const FString& Parameters)
{
    LDLog::FRateLimit Limit(1.);
    uint32 Suppressed=99;
    TestTrue(TEXT("The first line always passes"),Limit.Allow(10.,Suppressed) && Suppressed==0);
    int32 Passed=0;
    for (int32 Frame=1; Frame<60; ++Frame) { Passed+=Limit.Allow(10.+Frame/60.,Suppressed) ? 1 : 0; }
    TestEqual(TEXT("A burst inside the interval writes nothing more"),Passed,0);
    TestTrue(TEXT("The next line after the interval carries the held-back count"),Limit.Allow(11.,Suppressed) && Suppressed==59);
    TestTrue(TEXT("The count starts again after it was reported"),Limit.Allow(12.5,Suppressed) && Suppressed==0);
    TestTrue(TEXT("A clock that went back never blocks forever"),Limit.Allow(1.,Suppressed));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlaytestLogPeriodicGateTest,"Lockdown.Rules.PlaytestLog.PeriodicGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlaytestLogPeriodicGateTest::RunTest(const FString& Parameters)
{
    LDLog::FPeriodicGate Gate(1000);
    TestTrue(TEXT("The first sample of a match is due"),Gate.Due(250));
    TestFalse(TEXT("Not again inside the same second"),Gate.Due(999));
    TestTrue(TEXT("Due at the next whole second"),Gate.Due(1000));
    TestFalse(TEXT("Once per boundary"),Gate.Due(1001) || Gate.Due(1999));
    TestTrue(TEXT("A long frame that skipped boundaries is one sample, not a burst"),Gate.Due(5300));
    TestFalse(TEXT("The missed boundaries are not replayed"),Gate.Due(5301) || Gate.Due(5999));
    TestTrue(TEXT("Samples realign to whole seconds"),Gate.Due(6000));
    TestTrue(TEXT("A new match restarts its authority clock and the gate with it"),Gate.Due(0));
    TestFalse(TEXT("The restarted gate keeps the period"),Gate.Due(500));
    int32 Samples=0;
    LDLog::FPeriodicGate Summary(10000);
    for (int64 Ms=0; Ms<=60000; Ms+=16) { Samples+=Summary.Due(Ms) ? 1 : 0; }
    TestEqual(TEXT("Ten-second summaries over one minute of 60 Hz frames"),Samples,7);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlaytestLogMarkMatchTest,"Lockdown.Rules.PlaytestLog.MarkMatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlaytestLogMarkMatchTest::RunTest(const FString& Parameters)
{
    using LDPlaytest::InRunningMatch;
    TestTrue(TEXT("A mark of the current match during development is recorded"),InRunningMatch(7,7,ELDMatchPhase::Development));
    TestTrue(TEXT("Also while the flagpole is open"),InRunningMatch(7,7,ELDMatchPhase::CaptureOpen));
    TestTrue(TEXT("And during a rest (#198)"),InRunningMatch(7,7,ELDMatchPhase::Rest));
    for (const ELDMatchPhase Phase : {ELDMatchPhase::Lobby,ELDMatchPhase::Starting,ELDMatchPhase::Results,ELDMatchPhase::Resetting,
        ELDMatchPhase::Closing,ELDMatchPhase::Faulted})
    {
        TestFalse(FString::Printf(TEXT("No mark outside the running match: %s"),*LDLog::EnumName(Phase)),InRunningMatch(7,7,Phase));
    }
    TestFalse(TEXT("A delayed mark of the previous match never lands in the next one"),InRunningMatch(6,7,ELDMatchPhase::Development));
    TestFalse(TEXT("Nor one sent for a match the Host has not started"),InRunningMatch(8,7,ELDMatchPhase::Development));
    TestFalse(TEXT("No match is no mark"),InRunningMatch(0,0,ELDMatchPhase::Development));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlaytestLogPerfWindowTest,"Lockdown.Rules.PlaytestLog.PerfWindow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlaytestLogPerfWindowTest::RunTest(const FString& Parameters)
{
    // The ten-second summary is the HUD's frame calculation over a longer window with a hitch threshold.
    LDHUD::FFrameDiagnostics Window(10.,.1);
    int32 Closed=0;
    for (int32 Frame=0; Frame<590; ++Frame) { Closed+=Window.AddFrame(1./60) ? 1 : 0; }
    TestEqual(TEXT("Under ten seconds no summary is written"),Closed,0);
    Closed+=Window.AddFrame(.1) ? 1 : 0;
    Closed+=Window.AddFrame(.25) ? 1 : 0;
    TestEqual(TEXT("The window closes once it reaches ten seconds"),Closed,1);
    TestTrue(TEXT("Frames, average, peak and hitches of the closed window"),Window.Frames==592 && Window.Hitches==2
        && FMath::IsNearlyEqual(Window.PeakMs,250.) && FMath::IsNearlyEqual(Window.FrameMs,1000.*(590./60+.35)/592,.001));
    int32 Next=0;
    bool bClosed=false;
    while (!bClosed && Next<700) { bClosed=Window.AddFrame(1./60); ++Next; }
    TestTrue(TEXT("The next window starts clean"),bClosed && Window.Hitches==0 && Window.Frames==uint32(Next)
        && FMath::IsNearlyEqual(Window.FPS,60.,.01));
    LDHUD::FFrameDiagnostics Hud;
    for (int32 Frame=0; Frame<29; ++Frame) { Hud.AddFrame(1./60); }
    TestTrue(TEXT("The HUD keeps its half-second window and counts no hitches"),Hud.AddFrame(.2) && Hud.Hitches==0 && Hud.Frames==30);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlaytestLogSharedFileTest,"Lockdown.Rules.PlaytestLog.SharedFile",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlaytestLogSharedFileTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("An ordinary game run writes the shared log"),LDLogFile::ShouldWrite(TEXT("L_Frontend -game -windowed"),false));
    TestFalse(TEXT("An explicit -abslog keeps the run's own log only"),LDLogFile::ShouldWrite(TEXT("-game -abslog=\"C:/A/Host.log\""),false));
    TestFalse(TEXT("An unattended run keeps its own log only"),LDLogFile::ShouldWrite(TEXT("-game -unattended"),false));
    TestFalse(TEXT("A commandlet never writes the shared log"),LDLogFile::ShouldWrite(TEXT("-run=cook"),true));

    const FDateTime Started(2026,12,2,8,5,9);
    const FString Name=LDLogFile::FileName(TEXT("0.16.0"),Started,4242);
    TestEqual(TEXT("The file name carries the product version, UTC start and process"),Name,FString(TEXT("Lockdown-0.16.0-20261202T080509Z-4242.log")));
    TestEqual(TEXT("An invalid product reads unknown"),LDLogFile::FileName(TEXT("0.16"),Started,7),FString(TEXT("Lockdown-unknown-20261202T080509Z-7.log")));
    TestTrue(TEXT("Its own names are owned"),LDLogFile::IsOwnedName(Name) && LDLogFile::IsOwnedName(TEXT("Lockdown-unknown-20261202T080509Z-7.log")));
    TestFalse(TEXT("Other files are never owned"),LDLogFile::IsOwnedName(TEXT("Lockdown.log")) || LDLogFile::IsOwnedName(TEXT("Lockdown-0.16.0-20261202T080509Z-1.log.bak"))
        || LDLogFile::IsOwnedName(TEXT("notes.txt")));

    const FDateTime Now(2026,12,2);
    const TArray<LDLogFile::FEntry> Files{
        {TEXT("Lockdown-0.14.0-20261001T000000Z-1.log"),Now-FTimespan::FromDays(31)},
        {TEXT("Lockdown-0.16.0-20261102T000000Z-2.log"),Now-FTimespan::FromDays(29)},
        {TEXT("Lockdown-0.16.0-20261001T000000Z-3.log"),Now-FTimespan::FromDays(40)},
        {TEXT("notes.txt"),Now-FTimespan::FromDays(400)},
        {Name,Now-FTimespan::FromDays(60)}};
    TestEqual(TEXT("Only owned files older than 30 days, never the current one, expire"),LDLogFile::Expired(Files,Now,Name),
        TArray<FString>{TEXT("Lockdown-0.14.0-20261001T000000Z-1.log"),TEXT("Lockdown-0.16.0-20261001T000000Z-3.log")});
    return true;
}
#endif
