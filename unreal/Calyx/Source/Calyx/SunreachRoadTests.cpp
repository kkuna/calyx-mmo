#include "LodgeBoard.h"
#include "RoadCart.h"
#include "SunreachCamp.h"
#include "SunreachMotion.h"
#include "SunreachPeople.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxRoadRoundTest, "Calyx.Camp.CartAndEscortRound",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoadRoundTest::RunTest(const FString& Parameters)
{
	const double Period = RoadCartRoute::Period();
	if (!TestTrue(TEXT("The road has a bounded schedule"), Period > 60. && Period < 240.)) return false;
	const FVector Yard = RoadCartRoute::Yard(), Ford = RoadCartRoute::Turnround();
	TestTrue(TEXT("Separate work sites"), FVector::Dist2D(Yard, Ford) > 2000.);
	TestTrue(TEXT("Tub and mound replace grass"), RoadCartRoute::Covers(FVector2D(Yard)) && RoadCartRoute::Covers(FVector2D(Ford)));

	// Sample across the seam, once now and once after a long-running server has completed many trips.
	const int32 Samples = FMath::CeilToInt(Period * 20.);
	const double Dt = Period / Samples;
	bool bLoading = false, bUnloading = false, bFull = false, bEmpty = false;
	double CartSpeed = 0., EscortSpeed = 0., NearestArrival = DBL_MAX;
	FRoadCartPose Last = SampleRoadCart(-Dt);
	for (int32 I = 0; I <= Samples; ++I)
	{
		const double Now = I * Dt;
		const FRoadCartPose Current = SampleRoadCart(Now);
		const FVector Bed = Current.Cart.GetLocation(), Guard = Current.Escort.GetLocation();
		if (!Current.Cart.IsValid() || !Current.Escort.IsValid() || !(Current.Cargo01 >= 0.f && Current.Cargo01 <= 1.f))
		{
			AddError(FString::Printf(TEXT("Invalid cart or cargo at t=%.3f"), Now));
			return false;
		}
		if (I % 23 == 0)
		{
			const FRoadCartPose Late = SampleRoadCart(Now + Period * 12037.);
			if (!Current.Cart.Equals(Late.Cart, .01) || !Current.Escort.Equals(Late.Escort, .01)
				|| !FMath::IsNearlyEqual(Current.Cargo01, Late.Cargo01, .001f))
			{
				AddError(FString::Printf(TEXT("Timetable drift at t=%.3f"), Now));
				return false;
			}
		}
		CartSpeed = FMath::Max(CartSpeed, FVector::Dist2D(Bed, Last.Cart.GetLocation()) / Dt);
		EscortSpeed = FMath::Max(EscortSpeed, FVector::Dist2D(Guard, Last.Escort.GetLocation()) / Dt);
		if (Current.bStopped)
		{
			const float Diff = Current.Cargo01 - Last.Cargo01;
			if (Diff > .001f && FVector::Dist2D(Bed, Ford) < 300.) bLoading = true;
			if (Diff < -.001f && FVector::Dist2D(Bed, Yard) < 300.) bUnloading = true;
			if ((Diff > .001f && FVector::Dist2D(Bed, Ford) >= 300.)
				|| (Diff < -.001f && FVector::Dist2D(Bed, Yard) >= 300.))
			{
				AddError(TEXT("Cargo moved at the wrong end of the road"));
				return false;
			}
		}
		else
		{
			if (Current.Cargo01 > .99f) bFull = true;
			else if (Current.Cargo01 < .01f) bEmpty = true;
			else
			{
				AddError(TEXT("Partially unloaded cart left the yard"));
				return false;
			}
		}
		if (I % 5 == 0)
		{
			for (int32 Seat = 0; Seat < SunreachArrivals; ++Seat)
			{
				const FVector Arrival = SunreachCampSpawn(Seat).GetLocation();
				NearestArrival = FMath::Min(NearestArrival, FMath::Min(FVector::Dist2D(Arrival, Bed), FVector::Dist2D(Arrival, Guard)));
			}
		}
		Last = Current;
	}
	TestTrue(TEXT("Cart can be followed on foot"), CartSpeed > 100. && CartSpeed < 185.);
	TestTrue(TEXT("The escort walks the route without jumping"), EscortSpeed > 100. && EscortSpeed < 190.);
	TestTrue(TEXT("People arriving stay clear of the cart and escort"), NearestArrival > 180.);
	TestTrue(TEXT("Unload at camp, leave empty, load at the ford, return full"), bLoading && bUnloading && bFull && bEmpty);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalyxCampLandmarksTest, "Calyx.Camp.SharedLandmarks",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxCampLandmarksTest::RunTest(const FString& Parameters)
{
	const FVector Stand = LodgeBoardStand(), Sign = LodgeBoardSign(), Smith = SunreachMechanicStand();
	TestTrue(TEXT("Reading does not put the player inside the board"), FVector::Dist2D(Stand, Sign) > 80.);
	TestTrue(TEXT("Sign is above the reading spot"), Sign.Z > Stand.Z + 240. && FVector::Dist2D(Stand, Sign) < 180.);
	TestTrue(TEXT("Lodge and stash have distinct approach points"), FVector::Dist2D(Stand, SunreachStashPosition()) > 250.);
	TestTrue(TEXT("Mechanic still works at the forge"), FVector::Dist2D(Smith, SunreachForgePosition()) < 130.);
	for (int32 Seat = 0; Seat < SunreachArrivals; ++Seat)
	{
		const FVector P = SunreachCampSpawn(Seat).GetLocation();
		TestTrue(TEXT("Arrival is clear of the mechanic and reading stand"), FVector::Dist2D(P, Smith) > 135. && FVector::Dist2D(P, Stand) > 135.);
	}
	using namespace SunreachMotion;
	TestTrue(TEXT("The hammer lifts before a blow"), SmithAt(.4 * Beat).Lift > .15f);
	TestTrue(TEXT("The mechanic straightens and looks up between sets"), SmithAt(14.5 * Beat).Facing > .85f);
	return true;
}
#endif
