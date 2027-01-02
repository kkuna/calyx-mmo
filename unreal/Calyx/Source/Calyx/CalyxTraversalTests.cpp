#include "CalyxTraversalMoves.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxSlideRulesTest, "Calyx.Traversal.SlideRules", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FCalyxSlideRulesTest::RunTest(const FString&)
{
	constexpr float Dt = 1 / 60.f;
	const auto Slide = [](const float Climb, float& Distance)
	{
		float Speed = 735, Time = 0;
		for (Distance = 0; Speed >= CalyxSlide::EndSpeed && Time < 5; Time += Dt) { Speed = CalyxSlide::SpeedAfter(Speed, Climb, Dt); Distance += Speed * Dt; }
		return Time;
	};
	float Flat = 0, Down = 0, Up = 0;
	const float FlatFor = Slide(0, Flat), DownFor = Slide(-10, Down), UpFor = Slide(9, Up);
	TestTrue(TEXT("Flat: about 1.2 s"), FlatFor > 1.1f && FlatFor < 1.35f);
	TestTrue(TEXT("Flat: about 6 m"), Flat > 570 && Flat < 700);
	TestTrue(TEXT("Downhill is longer"), DownFor > FlatFor * 1.5f && Down > Flat * 1.5f);
	TestTrue(TEXT("Uphill is shorter"), UpFor < FlatFor && Up < Flat);
	TestTrue(TEXT("20 degrees down still slows her"), CalyxSlide::SpeedAfter(700, -20, Dt) < 700);
	TestTrue(TEXT("22 degrees down speeds her up"), CalyxSlide::SpeedAfter(700, -22, Dt) > 700);
	TestEqual(TEXT("The top speed holds"), CalyxSlide::SpeedAfter(CalyxSlide::TopSpeed, -40, 1), CalyxSlide::TopSpeed);

	const FVector East(1, 0, 0);
	const auto Turned = [&East](const FVector& Wish) { return float(FMath::RadiansToDegrees(CalyxSlide::HeadingAfter(East, Wish, 0.5f).HeadingAngle())); };
	TestEqual(TEXT("Steering turns 20 degrees in half a second"), Turned(FVector(0, 1, 0)), 20.f, 0.01f);
	TestEqual(TEXT("And to the other side"), Turned(FVector(0, -1, 0)), -20.f, 0.01f);
	TestEqual(TEXT("It stops at the wish"), Turned(FRotator(0, 5, 0).Vector()), 5.f, 0.01f);
	TestEqual(TEXT("Pulling back does not turn her"), Turned(FVector(-1, 0.1, 0)), 0.f, 0.01f);
	TestEqual(TEXT("Nor does no wish"), Turned(FVector::ZeroVector), 0.f, 0.01f);
	return true;
}

#endif
