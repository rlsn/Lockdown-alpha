#include "UI/LDFirstMatchGuide.h"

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
