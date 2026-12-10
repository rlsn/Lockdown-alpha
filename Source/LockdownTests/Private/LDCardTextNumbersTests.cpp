#include "Development/LDDemoContentCatalog.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

namespace LDCardTextNumbersTests
{
namespace
{
// An ASCII or full-width digit.
bool HasDigit(const FString& Text)
{
    for (const TCHAR Char : Text)
    {
        if ((Char >= TEXT('0') && Char <= TEXT('9')) || (Char >= 0xFF10 && Char <= 0xFF19)) { return true; }
    }
    return false;
}
}
}

// Card faces are number-free (product decision): every number a card has lives in its hover lines, computed from its
// parameters. So no card's description in the approved catalog may write a literal number into its text (a number typed
// there would drift from the parameters). No card is exempt today; an exemption must be named here with its reason.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCardTextNumbersTest, "Lockdown.Rules.CardFaceTextNumberFree",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCardTextNumbersTest::RunTest(const FString& Parameters)
{
    using namespace LDCardTextNumbersTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    if (!TestFalse(TEXT("The approved catalog has cards"), Content.Cards.IsEmpty())) { return false; }
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        const FLDDemoDisplayDefinition* Display = Content.FindDisplay(Card.Id);
        if (!TestTrue(Card.Id + TEXT(" has a description"), Display && !Display->DescriptionText.IsEmpty())) { continue; }
        TestFalse(Card.Id + TEXT(": the face text writes no digit: ") + Display->DescriptionText, HasDigit(Display->DescriptionText));
    }
    return true;
}

#endif
