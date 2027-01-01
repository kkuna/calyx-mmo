#include "CalyxHuntCredit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxHuntCreditTest, "Calyx.Hunt.PersonalCredit",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxHuntCreditTest::RunTest(const FString&)
{
	FCalyxHuntCredit Hunt;
	Hunt.Participate(FString());
	TestFalse(TEXT("An empty guest cannot earn a reward"), Hunt.CanClaim(FString()));
	for (int32 I = 0; I < 20; ++I)
	{
		const FString Id = FString::FromInt(I);
		Hunt.Participate(Id);
		Hunt.Participate(Id);
	}
	TestEqual(TEXT("Count participants once"), Hunt.Num(), 20);
	TestFalse(TEXT("A new occupant of a reserved seat cannot collect"), Hunt.Claim(TEXT("new")));
	for (int32 I = 0; I < 20; ++I)
	{
		const FString Returned = FString::FromInt(I);
		TestTrue(TEXT("A participant can claim"), Hunt.CanClaim(Returned));
		TestTrue(TEXT("One claim after returning"), Hunt.Claim(Returned));
		Hunt.Participate(Returned);
		TestFalse(TEXT("No duplicate for a late hit"), Hunt.Claim(Returned));
	}
	Hunt.Reset();
	TestFalse(TEXT("No carryover to a new fight"), Hunt.Claim(TEXT("0")));
	Hunt.Participate(TEXT("0"));
	TestTrue(TEXT("New participation counts"), Hunt.Claim(TEXT("0")));
	return true;
}
#endif
