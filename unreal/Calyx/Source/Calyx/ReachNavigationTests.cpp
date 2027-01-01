#include "CalyxMachineGroup.h"
#include "ReachNavigation.h"
#include "ReachTraversal.h"
#include "WestReach.h"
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

	// Bounds must cover the 48.5 m walkable rim and the valley west of it plus margin, creek bed (-190), and aqueduct ledge (292).
	const double ExpectedHalfXY = static_cast<double>(ReachTraversal::Rim + ReachNavigation::DefaultBoundsPadXYCm);
	TestEqual(TEXT("Bounds Min X"), Valley.Min.X, -ExpectedHalfXY - static_cast<double>(WestReach::Extension), 1e-3);
	TestEqual(TEXT("Bounds Max X"), Valley.Max.X, ExpectedHalfXY, 1e-3);
	TestEqual(TEXT("Bounds Min Y"), Valley.Min.Y, -ExpectedHalfXY, 1e-3);
	TestEqual(TEXT("Bounds Max Y"), Valley.Max.Y, ExpectedHalfXY, 1e-3);
	TestTrue(TEXT("Bounds cover creek bed"), Valley.Min.Z <= -250.0);
	TestTrue(TEXT("Bounds cover hillsides and relay"), Valley.Max.Z >= 1500.0);

	// The western flanks are the highest walkable ground. A machine on top of them still has to fit under the bounds.
	double Highest = -UE_BIG_NUMBER, Lowest = UE_BIG_NUMBER;
	for (double X = -WestReach::Extension - WestReach::Radius; X <= WestReach::Radius; X += 75.0)
		for (double Y = -WestReach::Radius; Y <= WestReach::Radius; Y += 75.0)
		{
			const FVector2D P(X, Y);
			if (!WestReach::Contains(P)) continue;
			const double Z = ReachTraversal::SurfaceZ(P);
			Highest = FMath::Max(Highest, Z);
			Lowest = FMath::Min(Lowest, Z);
		}
	TestTrue(TEXT("Bounds clear the highest walkable ground by 3 m"), Valley.Max.Z >= Highest + 300.0);
	TestTrue(TEXT("Bounds clear the lowest walkable ground by 1 m"), Valley.Min.Z <= Lowest - 100.0);

	// Walkable region: one rounded strip that keeps the whole eastern disc and roughly doubles the area.
	TestEqual(TEXT("Walkable region and rim agree"), WestReach::Radius, ReachTraversal::Rim);
	TestTrue(TEXT("East edge kept"), WestReach::Contains(FVector2D(4849.0, 0.0)) && !WestReach::Contains(FVector2D(4851.0, 0.0)));
	TestTrue(TEXT("Flanks run straight"), WestReach::Contains(FVector2D(-4200.0, 4849.0)) && !WestReach::Contains(FVector2D(-4200.0, -4851.0)));
	TestTrue(TEXT("Far end is rounded"), WestReach::Contains(FVector2D(-13249.0, 0.0)) && !WestReach::Contains(FVector2D(-13000.0, 2500.0)));
	const double Disc = UE_DOUBLE_PI * FMath::Square(double(WestReach::Radius)), Strip = 2.0 * WestReach::Radius * WestReach::Extension;
	TestTrue(TEXT("Walkable area at least doubles"), Disc + Strip >= 2.0 * Disc);

	// Nothing solid from the layout may close the highway before the depot.
	int32 Blocking = 0;
	for (const FReachSolid& Solid : ReachSolids())
	{
		const FVector2D P(Solid.At.GetLocation());
		if (Solid.Shape == EReachShape::Box || P.X > -3000.0 || WestReach::InClearing(P, 200.0)) continue;
		const double Wide = Solid.Shape == EReachShape::Trunk ? Solid.Half.X : 118.0 * Solid.At.GetScale3D().X;
		if (WestReach::RoadDistance(P) - Wide < 110.0) ++Blocking;
	}
	TestEqual(TEXT("Trees and boulders standing on the highway"), Blocking, 0);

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FReachPlantingClearingsTest,
	"Calyx.Planting.Clearings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FReachPlantingClearingsTest::RunTest(const FString& Parameters)
{
	// Machines need room to stand, turn and be read. A machine that moved needs its clearing moved with it: Clearings in ReachPlanting.inl.
	struct FTall { FVector2D At; double Wide; };
	TArray<FTall> Tall;
	for (const FReachSolid& Solid : ReachSolids())
		if (Solid.Shape == EReachShape::Trunk) Tall.Add({ FVector2D(Solid.At.GetLocation()), Solid.Half.X });
		else if (Solid.Shape == EReachShape::Hull && Solid.Hull && FCString::Strstr(Solid.Hull, TEXT("Boulder"))) Tall.Add({ FVector2D(Solid.At.GetLocation()), 118.0 * Solid.At.GetScale3D().X });
	TestTrue(TEXT("The whole Reach is planted"), Tall.Num() > 2000);

	double Least = UE_BIG_NUMBER;
	for (const FCalPlacement& Row : CalyxPlacements::All())
	{
		if (Row.X > -10000 && Row.X < 6000 && FMath::Abs(Row.Y) < 6000) continue; // the first region's own, tuned among its trees: they look for open ground themselves
		for (int32 Member = 0; Member < Row.Count; ++Member)
		{
			const FVector2D Spot = CalyxGroups::Spot(FVector2D(Row.X, Row.Y), Row.YawDeg, Row.SpacingCm, Row.Count, Member);
			double Nearest = UE_BIG_NUMBER;
			for (const FTall& It : Tall) Nearest = FMath::Min(Nearest, (It.At - Spot).Size() - It.Wide);
			TestTrue(FString::Printf(TEXT("%s, machine %d, has 6 m of open ground (%.0f cm)"), Row.Id, Member + 1, Nearest), Nearest >= 600.0);
			Least = FMath::Min(Least, Nearest);
		}
	}
	AddInfo(FString::Printf(TEXT("%d trees and boulders. The nearest to a machine is %.0f cm away"), Tall.Num(), Least));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
