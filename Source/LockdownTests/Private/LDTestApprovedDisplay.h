#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Internationalization/StringTableCoreFwd.h"

class FAutomationTestBase;
struct FLDDemoContentDefinitions;

// Approved display names for rule tests (#111): read from the isolated LDDemoContentFixtures approved_base that
// RunTests exports, so a test compares against the catalog's entry names instead of repeating them. No live-data fallback.
namespace LDTestApprovedDisplay
{
// Name text by display id; false, with a test error, when the fixture is missing or invalid.
bool Names(FAutomationTestBase& Test,TMap<FString,FString>& Out);
// A test's own string table: Begin, Put, Register; it is unregistered by Unregister or when the scope ends, and only if
// this object registered it.
struct FScopedTable
{
    FScopedTable()=default;
    FScopedTable(const FScopedTable&)=delete;
    FScopedTable& operator=(const FScopedTable&)=delete;
    ~FScopedTable();
    void Begin(FName InTable);
    // Development game targets also compile these tests; only editor builds have the dev-notes overload. Empty keys are skipped.
    void Put(const FString& Key,const FString& Value);
    void Register();
    void Unregister();
    // Each id's approved name under "<id>.name" in InTable, keeping the names in OutNames; false, with a test error and
    // nothing registered, when one is missing.
    bool RegisterFixture(FAutomationTestBase& Test,FName InTable,TConstArrayView<const TCHAR*> Ids,TMap<FString,FString>& OutNames);
    // The game registers the approved display table at startup; when this editor session has not, the approved names and
    // descriptions are registered for the rendered faces (nothing is registered, or later unregistered, when it has).
    bool RegisterApproved(FAutomationTestBase& Test,const FLDDemoContentDefinitions& Content);
    FName Table;
private:
    FStringTablePtr Pending;
    bool bRegistered=false;
};
}
#endif
