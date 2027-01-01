#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FReachNavigationBoundsAndClearanceMathTest,
	"Calyx.Navigation.BoundsAndClearanceMath",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FReachNavigationBoundsAndClearanceMathTest::RunTest(const FString& Parameters)
{
	const FBox Valley = ReachNavigation::DefaultValleyBounds();
	TestTrue(TEXT("Valley bounds valid"), Valley.IsValid != 0);

	// Bounds must cover the entire 48.5 m walkable rim plus margin, creek bed (-190), and aqueduct ledge (292).
	const double ExpectedHalfXY = static_cast<double>(ReachTraversal::Rim + ReachNavigation::DefaultBoundsPadXYCm);
	TestEqual(TEXT("Bounds Min X"), Valley.Min.X, -ExpectedHalfXY, 1e-3);
	TestEqual(TEXT("Bounds Max X"), Valley.Max.X, ExpectedHalfXY, 1e-3);
	TestEqual(TEXT("Bounds Min Y"), Valley.Min.Y, -ExpectedHalfXY, 1e-3);
	TestEqual(TEXT("Bounds Max Y"), Valley.Max.Y, ExpectedHalfXY, 1e-3);
	TestTrue(TEXT("Bounds cover creek bed"), Valley.Min.Z <= -250.0);
	TestTrue(TEXT("Bounds cover hillsides and relay"), Valley.Max.Z >= 1500.0);

	// Swept sphere clearance for standard (52 cm) and large beasts (90-110 cm):
	// bottom must clear 36 cm stairs and center must clear 44.5 deg walkable slopes (1 / cos(44.5) ~= 1.402).
	constexpr float SlopeTangentFactor = 1.403f;
	for (const float Radius : { 38.f, 52.f, 90.f, 100.f, 110.f })
	{
		const float CenterZ = ReachNavigation::ComputeSweepCenterZ(Radius);
		const float BottomZ = CenterZ - Radius;
		TestTrue(FString::Printf(TEXT("R=%.0f clears 36 cm step"), Radius), BottomZ >= ReachNavigation::DefaultStepHeightCm + 6.f);
		TestTrue(FString::Printf(TEXT("R=%.0f clears 44.5 deg slope"), Radius), CenterZ >= Radius * SlopeTangentFactor);
		TestTrue(FString::Printf(TEXT("R=%.0f still catches 62 cm obstacle"), Radius), BottomZ < 62.f);
	}

	// Single-tick vertical step allowance covers 32 cm stairs and 44.5 deg slopes without permitting roof teleports.
	const float ShortStepZ = ReachNavigation::ComputeMaxStepDeltaZ(10.f);
	TestTrue(TEXT("Short horizontal step allows 32 cm stair"), ShortStepZ >= 36.f);
	TestTrue(TEXT("Short horizontal step rejects 120 cm wall top"), ShortStepZ < 100.f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FReachNavigationPathFollowerMathTest,
	"Calyx.Navigation.PathFollowerHelpers",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FReachNavigationPathFollowerMathTest::RunTest(const FString& Parameters)
{
	// Waypoint progression advances past reached points and stops at the next unreached point.
	const TArray<FVector> Points = {
		FVector(0.0, 0.0, 0.0),
		FVector(100.0, 0.0, 10.0),
		FVector(120.0, 10.0, 12.0),
		FVector(400.0, 0.0, 60.0),
	};
	TestEqual(TEXT("Skips close consecutive waypoints"),
		FReachPath::AdvanceWaypointIndex(FVector(110.0, 5.0, 10.0), Points, 1, 30.f), 3);
	TestEqual(TEXT("Does not advance if vertical separation exceeds floor band"),
		FReachPath::AdvanceWaypointIndex(FVector(100.0, 0.0, 260.0), Points, 1, 30.f), 1);

	// Tangential wall slide removes inward normal component while keeping forward progress along wall.
	FVector Slide = FVector::ZeroVector;
	const bool bHasSlide = FReachPath::ComputeWallSlideDirection(FVector(1.0, 1.0, 0.0), FVector(-1.0, 0.0, 0.0), Slide);
	TestTrue(TEXT("Diagonal wall hit yields slide direction"), bHasSlide);
	TestEqual(TEXT("Slide X removed"), Slide.X, 0.0, 1e-4);
	TestEqual(TEXT("Slide Y preserved"), Slide.Y, 1.0, 1e-4);
	TestEqual(TEXT("Slide Z stays flat"), Slide.Z, 0.0, 1e-4);

	// Head-on perpendicular wall hit cannot slide cleanly (prevents jittering into walls).
	TestFalse(TEXT("Head-on wall hit rejects slide"),
		FReachPath::ComputeWallSlideDirection(FVector(1.0, 0.0, 0.0), FVector(-1.0, 0.0, 0.0), Slide));

	// Repath throttling respects interval and goal-delta threshold for cheap multi-machine updates.
	const FVector GoalA(1000.0, 0.0, 0.0);
	TestFalse(TEXT("Does not repath before interval expires"),
		FReachPath::ShouldRepath(1.10, 1.30, true, true, GoalA, FVector(2000.0, 0.0, 0.0), 90.f));
	TestFalse(TEXT("Does not repath when goal moved less than threshold"),
		FReachPath::ShouldRepath(1.50, 1.30, true, true, GoalA, FVector(1050.0, 0.0, 0.0), 90.f));
	TestTrue(TEXT("Repaths when interval expired and goal moved past threshold"),
		FReachPath::ShouldRepath(1.50, 1.30, true, true, GoalA, FVector(1120.0, 0.0, 0.0), 90.f));
	TestTrue(TEXT("Repaths immediately when no valid path and timer ready"),
		FReachPath::ShouldRepath(1.50, 1.30, false, true, GoalA, GoalA, 90.f));

	// Null world safety & Reset hygiene.
	TestFalse(TEXT("Null world is not authority nav world"), ReachNavigation::IsAuthorityNavWorld(nullptr));
	TestFalse(TEXT("Null world is not ready"), ReachNavigation::IsReady(nullptr));

	FReachPath Path;
	Path.Reset();
	TestFalse(TEXT("Fresh path has no waypoints"), Path.HasPath());
	TestFalse(TEXT("Fresh path is not blocked"), Path.IsBlocked());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
