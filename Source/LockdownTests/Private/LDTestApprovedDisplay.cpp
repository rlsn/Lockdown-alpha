#include "LDTestApprovedDisplay.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Development/LDDemoContentCatalog.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

bool LDTestApprovedDisplay::Names(FAutomationTestBase& Test,TMap<FString,FString>& Out)
{
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;
    if(!LDTestApprovedFixture::Read(Test,Snapshot)){return false;}
    Out.Reset();
    for(const FLDDemoDisplayDefinition& Display:Snapshot->Get().Display){Out.Add(Display.Id,Display.NameText);}
    if(Out.IsEmpty()){Test.AddError(TEXT("The approved catalog has no display rows."));return false;}
    return true;
}
LDTestApprovedDisplay::FScopedTable::~FScopedTable(){Unregister();}
void LDTestApprovedDisplay::FScopedTable::Begin(FName InTable)
{Table=InTable;Pending=FStringTable::NewStringTable();Pending->SetNamespace(Table.ToString());}
void LDTestApprovedDisplay::FScopedTable::Put(const FString& Key,const FString& Value)
{
    if(Key.IsEmpty()){return;}
#if WITH_EDITORONLY_DATA
    Pending->SetSourceString(FTextKey(*Key),Value,FString());
#else
    Pending->SetSourceString(FTextKey(*Key),Value);
#endif
}
void LDTestApprovedDisplay::FScopedTable::Register()
{FStringTableRegistry::Get().RegisterStringTable(Table,Pending.ToSharedRef());Pending.Reset();bRegistered=true;}
void LDTestApprovedDisplay::FScopedTable::Unregister()
{if(bRegistered){FStringTableRegistry::Get().UnregisterStringTable(Table);bRegistered=false;}}
bool LDTestApprovedDisplay::FScopedTable::RegisterFixture(FAutomationTestBase& Test,FName InTable,TConstArrayView<const TCHAR*> Ids,
    TMap<FString,FString>& OutNames)
{
    if(!Names(Test,OutNames)){return false;}
    Begin(InTable);
    for(const TCHAR* Id:Ids)
    {
        const FString* Name=OutNames.Find(Id);
        if(!Name){Test.AddError(FString::Printf(TEXT("The approved catalog has no display name for %s."),Id));return false;}
        Put(FString(Id)+TEXT(".name"),*Name);
    }
    Register();
    return true;
}
bool LDTestApprovedDisplay::FScopedTable::RegisterApproved(FAutomationTestBase& Test,const FLDDemoContentDefinitions& Content)
{
    TMap<FString,FString> Approved;
    if(!Names(Test,Approved)||Content.Display.IsEmpty()){return false;}
    const FName Namespace(*Content.Display[0].Namespace);
    if(FStringTableRegistry::Get().FindStringTable(Namespace).IsValid()){return true;}
    Begin(Namespace);
    for(const FLDDemoDisplayDefinition& Row:Content.Display)
    {
        const FString* Name=Approved.Find(Row.Id);
        if(!Name||Row.Namespace!=Table.ToString()){continue;}
        Put(Row.NameKey,*Name);Put(Row.DescriptionKey,Row.DescriptionText);
    }
    Register();
    return true;
}
#endif
