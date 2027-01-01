#include "CalyxHuntLedger.h"
#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "CalyxHuntLedgerChecks.inl"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxPersonalLootTest,
	"Calyx.Hunt.SalvageTransactions", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPersonalLootTest::RunTest(const FString& Parameters)
{
	return CalyxHuntLedgerChecks();
}
#endif
