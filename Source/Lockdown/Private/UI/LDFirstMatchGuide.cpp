#include "UI/LDFirstMatchGuide.h"

#include "Framework/LDCaptureTypes.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
const TCHAR* const FirstMatchSection=TEXT("Lockdown.FirstMatch");
const TCHAR* const FirstMatchKey=TEXT("bFinished");

void WriteFinished(bool bFinished)
{
    if(!GConfig){return;}
    GConfig->SetBool(FirstMatchSection,FirstMatchKey,bFinished,GGameUserSettingsIni);
    GConfig->Flush(false,GGameUserSettingsIni);
}
}

bool LDFirstMatchGuide::IsActive()
{
    bool bFinished=false;
    if(GConfig){GConfig->GetBool(FirstMatchSection,FirstMatchKey,bFinished,GGameUserSettingsIni);}
    return !bFinished;
}

void LDFirstMatchGuide::MarkMatchFinished()
{
    if(IsActive()){WriteFinished(true);}
}

void LDFirstMatchGuide::Reset()
{
    WriteFinished(false);
}

void LDFirstMatchGuide::BeatsOf(const FLDPublicMatchView& Public,FActState& State)
{
    State.bOpeningPlanning=Public.Phase==ELDMatchPhase::Rest&&Public.Timeline.Step==ELDRestStep::Build&&Public.Timeline.RestIndex==0
        &&!Public.Daily.bVoteOpen&&Public.Daily.Candidates.Num()>0;
    State.bFirstField=Public.Phase==ELDMatchPhase::Development&&!Public.Showdown.bStarted&&Public.Timeline.FieldSegment==0;
    State.bFinalTurfLocked=Public.Showdown.bStarted&&(Public.Phase==ELDMatchPhase::CaptureOpen||Public.Phase==ELDMatchPhase::Development)
        &&Public.CircleState==ELDCircleState::NotOpen&&Public.Emblems.IsEmpty();
}

LDFirstMatchGuide::EAct LDFirstMatchGuide::NextAct(const FActState& State,uint8& Told)
{
    if(!State.bLaneFree){return EAct::None;}
    EAct Due=EAct::None;
    if(State.bOpeningPlanning){Due=EAct::PickCard;}
    else if(State.bFirstField&&State.bAlive&&!State.bInCombat&&!State.bPageOpen&&State.UnspentPoints>0){Due=EAct::Points;}
    else if(State.bFinalTurfLocked){Due=EAct::FinalTurf;}
    const uint8 Bit=uint8(1u<<uint8(Due));
    if(Due==EAct::None||(Told&Bit)!=0){return EAct::None;}
    Told|=Bit;
    return Due;
}

FString LDFirstMatchGuide::PickCardLine(const FString& BuildKey,const FString& SlotKey,bool bPageOpen)
{
    return bPageOpen?FString::Printf(TEXT("挑牌装 %s 槽"),*SlotKey):FString::Printf(TEXT("[%s] 挑牌装 %s 槽"),*BuildKey,*SlotKey);
}

FString LDFirstMatchGuide::PointsLine(const FString& StatKey)
{
    return FString::Printf(TEXT("按住 [%s] 秒加点凑门槛"),*StatKey);
}

FString LDFirstMatchGuide::FinalTurfLine(int32 WinScore)
{
    return FString::Printf(TEXT("终局杀人不算分！中心喷满拿章 → 送栈桥交够 %d 枚封王"),WinScore);
}