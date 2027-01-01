#include "CalyxPassage.h"
#include "CalyxValley.h"
#include "WestReach.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
FCalPassageCheck MakeValidEnterCheck()
{
	FCalPassageCheck Check;
	// Route terrace waypoint (~3515, 365) standing on the Z=140 middle plinth slab.
	Check.Location = FVector(3515.0, 365.0, 232.0);
	Check.FeetZ = 140.0;
	Check.Now = 100.0;
	Check.LastPassageTime = CalyxRescue::InactiveTime;
	Check.FoundryEngagedUntil = CalyxRescue::InactiveTime;
	Check.bAlive = true;
	Check.bDowned = false;
	Check.bRescuing = false;
	Check.bConnected = true;
	Check.bAway = false;
	Check.bGrounded = true;
	Check.bDodging = false;
	Check.bInCombat = false;
	Check.bFittingActive = false;
	return Check;
}

FCalPassageCheck MakeValidLeaveCheck()
{
	FCalPassageCheck Check = MakeValidEnterCheck();
	const FVector Anchor = CalyxPassage::FoundryReturnAnchor();
	Check.Location = FVector(Anchor.X, Anchor.Y, 95.0);
	Check.FeetZ = 0.0;
	return Check;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxReachCheckpointBounds,
	"Calyx.Passage.WestReachCheckpoints",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxReachCheckpointBounds::RunTest(const FString& Parameters)
{
	using CalyxPassage::IsInsideReachPlayableRim;
	for (const FVector2D& P : { WestReach::LostCart, WestReach::Lookout, WestReach::Depot, FVector2D(-4875, 0) })
	{
		TestTrue(TEXT("The western routes accept a normal saved location"), IsInsideReachPlayableRim(P));
	}
	TestTrue(TEXT("The path along the north bank remains playable"), IsInsideReachPlayableRim(FVector2D(-6850, -4400)));
	TestTrue(TEXT("The whole valley's ground is loaded"), Valley::Map().Z != nullptr);
	TestTrue(TEXT("The old south wall is open ground now"), IsInsideReachPlayableRim(FVector2D(-6500, 4900)));
	TestTrue(TEXT("So is the ground past the ford"), IsInsideReachPlayableRim(FVector2D(4800, 0)));
	for (const Valley::FRoad& Road : Valley::Roads())
		for (const FVector2D& P : Road.Points)
			if (!IsInsideReachPlayableRim(P)) AddError(FString::Printf(TEXT("%s runs outside the valley at %s"), *Road.Name, *P.ToString()));
	TestFalse(TEXT("The bank west of the Reach is scenery"), IsInsideReachPlayableRim(FVector2D(-40000, 0)));
	TestFalse(TEXT("The ridge between the Reach and Redrock is scenery"), IsInsideReachPlayableRim(FVector2D(20000, 30000)));
	TestFalse(TEXT("Past the eastern mesas is scenery"), IsInsideReachPlayableRim(FVector2D(97000, 0)));
	TestFalse(TEXT("Off the map is not ground at all"), IsInsideReachPlayableRim(FVector2D(180000, 0)));
	for (const Valley::FWall& W : Valley::Walls())
		if (IsInsideReachPlayableRim((W.A + W.B) * 0.5)) { AddError(TEXT("A capsule could be restored inside a wall")); break; }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPassageZonesTest,
	"Calyx.Passage.OutboundAndReturnZones",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPassageZonesTest::RunTest(const FString&)
{
	// Outbound Emerald Reach relay terrace bounds
	TestTrue(TEXT("Terrace route waypoint (3515,365) is in outbound zone"),
		CalyxPassage::IsInReachOutboundZone(FVector(3515.0, 365.0, 232.0), 140.0));

	const FVector Marker = CalyxPassage::ReachOutboundMarkerLocation();
	TestTrue(TEXT("Front plinth outbound marker is in outbound zone"),
		CalyxPassage::IsInReachOutboundZone(Marker + FVector(0.0, 0.0, 92.0), Marker.Z));
	TestEqual(TEXT("Outbound marker stands on upper plinth slab Z=172"), Marker.Z, 172.0, 1e-2);

	// Height and range rejections in Emerald Reach
	TestFalse(TEXT("Creek ford below terrace is rejected"),
		CalyxPassage::IsInReachOutboundZone(FVector(3280.0, 339.0, 24.0), -68.0));
	TestFalse(TEXT("Ground beneath plinth edge fails height check"),
		CalyxPassage::IsInReachOutboundZone(FVector(3515.0, 365.0, 92.0), 0.0));
	TestFalse(TEXT("High aqueduct ledge fails height check"),
		CalyxPassage::IsInReachOutboundZone(FVector(3900.0, 430.0, 442.0), 350.0));
	TestFalse(TEXT("Emerald clearing is out of outbound range"),
		CalyxPassage::IsInReachOutboundZone(FVector(300.0, 0.0, 232.0), 140.0));

	// Foundry return anchor at local (-2700, 0) = (177300, 0, 0)
	const FVector ReturnAnchor = CalyxPassage::FoundryReturnAnchor();
	TestEqual(TEXT("Foundry return anchor X is 177300"), ReturnAnchor.X, 177300.0, 1e-3);
	TestEqual(TEXT("Foundry return anchor Y is 0"), ReturnAnchor.Y, 0.0, 1e-3);
	TestTrue(TEXT("Foundry return anchor is inside Foundry"), CalyxRescue::IsInFoundry(ReturnAnchor));
	TestTrue(TEXT("Standing at Foundry return anchor is in return zone"),
		CalyxPassage::IsInFoundryReturnZone(ReturnAnchor + FVector(0.0, 0.0, 95.0), 0.0));
	TestFalse(TEXT("Foundry arena center cannot trigger return"),
		CalyxPassage::IsInFoundryReturnZone(CalyxRescue::FoundryCenter + FVector(0.0, 0.0, 95.0), 0.0));
	TestFalse(TEXT("Excessive height in Foundry alcove fails height check"),
		CalyxPassage::IsInFoundryReturnZone(ReturnAnchor + FVector(0.0, 0.0, 320.0), 228.0));

	// Arrival around (-2240, 0) never overlaps the return zone at (-2700, 0) (no accidental bounce-back)
	TArray<FVector2D> PlacedArrival;
	for (uint8 Seat = 0; Seat < 20; ++Seat)
	{
		const FVector2D ArrivalXY = CalyxRescue::SelectFoundrySafeSpawn2D(
			Seat,
			CalyxRescue::DefaultCapsuleRadiusCm,
			PlacedArrival,
			[](const FVector2D&) { return true; });
		PlacedArrival.Add(ArrivalXY);
		TestFalse(TEXT("Foundry arrival seat is outside return interact zone"),
			CalyxPassage::IsInFoundryReturnZone(FVector(ArrivalXY.X, ArrivalXY.Y, 95.0), 0.0));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPassageEligibilityTest,
	"Calyx.Passage.EligibilityCooldownAndEngagement",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPassageEligibilityTest::RunTest(const FString&)
{
	// Valid enter and leave
	TestEqual(TEXT("Valid terrace player can enter Foundry"),
		CalyxPassage::ValidateEnterFoundry(MakeValidEnterCheck()), ECalPassageBlockReason::None);
	TestEqual(TEXT("Valid unengaged alcove player can leave Foundry"),
		CalyxPassage::ValidateLeaveFoundry(MakeValidLeaveCheck()), ECalPassageBlockReason::None);

	// Double-F / chaining cooldown
	{
		FCalPassageCheck EnterCd = MakeValidEnterCheck();
		EnterCd.LastPassageTime = 99.2;
		TestEqual(TEXT("Enter rejected during cooldown"),
			CalyxPassage::ValidateEnterFoundry(EnterCd), ECalPassageBlockReason::Cooldown);
		TestTrue(TEXT("Mantle grace active right after arrival"),
			CalyxPassage::IsInPostPassageMantleGrace(99.8, 100.0));
		TestFalse(TEXT("Mantle grace clears after 0.4s"),
			CalyxPassage::IsInPostPassageMantleGrace(99.5, 100.0));

		EnterCd.Now = 100.75; // 1.55s > 1.5s
		TestEqual(TEXT("Enter allowed once cooldown expires"),
			CalyxPassage::ValidateEnterFoundry(EnterCd), ECalPassageBlockReason::None);

		FCalPassageCheck LeaveCd = MakeValidLeaveCheck();
		LeaveCd.LastPassageTime = 99.0;
		TestEqual(TEXT("Leave rejected during cooldown"),
			CalyxPassage::ValidateLeaveFoundry(LeaveCd), ECalPassageBlockReason::Cooldown);
	}

	// No mid-fight escape from Foundry while engaged or out in the arena
	{
		FCalPassageCheck MidArena = MakeValidLeaveCheck();
		MidArena.Location = CalyxRescue::FoundryCenter + FVector(0.0, 0.0, 95.0);
		TestEqual(TEXT("Mid-arena leave rejected by range"),
			CalyxPassage::ValidateLeaveFoundry(MidArena), ECalPassageBlockReason::OutOfRange);

		FCalPassageCheck Engaged = MakeValidLeaveCheck();
		Engaged.FoundryEngagedUntil = 102.0; // took damage 1s ago
		TestEqual(TEXT("Engaged player in alcove cannot leave yet"),
			CalyxPassage::ValidateLeaveFoundry(Engaged), ECalPassageBlockReason::EngagedInFoundry);

		Engaged.Now = 102.0;
		TestEqual(TEXT("Retreated player can leave once engagement quiet window elapses"),
			CalyxPassage::ValidateLeaveFoundry(Engaged), ECalPassageBlockReason::None);
	}

	// Reject dead, downed, rescuing, away, uncontrolled, airborne, dodge, combat, fitting
	auto CheckCommonRejections = [&](const FCalPassageCheck& Base, TFunctionRef<ECalPassageBlockReason(const FCalPassageCheck&)> Eval)
	{
		FCalPassageCheck C = Base; C.bAlive = false;
		TestEqual(TEXT("Dead rejected"), Eval(C), ECalPassageBlockReason::DeadOrDowned);

		C = Base; C.bDowned = true;
		TestEqual(TEXT("Downed rejected"), Eval(C), ECalPassageBlockReason::DeadOrDowned);

		C = Base; C.bRescuing = true;
		TestEqual(TEXT("Rescuing rejected"), Eval(C), ECalPassageBlockReason::Rescuing);

		C = Base; C.bAway = true;
		TestEqual(TEXT("Away rejected"), Eval(C), ECalPassageBlockReason::DisconnectedOrAway);

		C = Base; C.bConnected = false;
		TestEqual(TEXT("Uncontrolled rejected"), Eval(C), ECalPassageBlockReason::DisconnectedOrAway);

		C = Base; C.bGrounded = false;
		TestEqual(TEXT("Airborne rejected"), Eval(C), ECalPassageBlockReason::NotGrounded);

		C = Base; C.bDodging = true;
		TestEqual(TEXT("Dodging rejected"), Eval(C), ECalPassageBlockReason::Dodging);

		C = Base; C.bInCombat = true;
		TestEqual(TEXT("Mid-action/combat rejected"), Eval(C), ECalPassageBlockReason::InCombat);

		C = Base; C.bFittingActive = true;
		TestEqual(TEXT("Active fitting rejected"), Eval(C), ECalPassageBlockReason::FittingActive);
	};

	CheckCommonRejections(MakeValidEnterCheck(), CalyxPassage::ValidateEnterFoundry);
	CheckCommonRejections(MakeValidLeaveCheck(), CalyxPassage::ValidateLeaveFoundry);

	// Wrong-zone guards
	{
		FCalPassageCheck EnterFromFoundry = MakeValidLeaveCheck();
		TestEqual(TEXT("Cannot enter Foundry when already in Foundry"),
			CalyxPassage::ValidateEnterFoundry(EnterFromFoundry), ECalPassageBlockReason::WrongZone);

		FCalPassageCheck LeaveFromReach = MakeValidEnterCheck();
		TestEqual(TEXT("Cannot leave Foundry when in Emerald Reach"),
			CalyxPassage::ValidateLeaveFoundry(LeaveFromReach), ECalPassageBlockReason::WrongZone);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxPassageReturnSpawnTest,
	"Calyx.Passage.SafeReturnSearchAndFacing",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxPassageReturnSpawnTest::RunTest(const FString&)
{
	const float CapsuleR = CalyxRescue::DefaultCapsuleRadiusCm;
	const double MinSep = static_cast<double>(2.0f * CapsuleR + CalyxRescue::SpawnPawnClearanceCm);
	const FVector2D Relay2D(CalyxPassage::ReachRelaySite.X, CalyxPassage::ReachRelaySite.Y);
	const FVector BeaconC = CalyxPassage::RelayLocalToWorld(358.0, 140.0, 18.0);
	const FVector PennantB = CalyxPassage::RelayLocalToWorld(215.0, -355.0, 18.0);
	const FVector2D BeaconC2D(BeaconC.X, BeaconC.Y);
	const FVector2D PennantB2D(PennantB.X, PennantB.Y);

	// All 20 seats land on solid plinth slabs, clear of cradle/BeaconC/PennantB, inside Reach rim, non-overlapping
	TArray<FVector2D> Placed;
	for (uint8 Seat = 0; Seat < 20; ++Seat)
	{
		const FVector2D Chosen = CalyxPassage::SelectReachReturnSpawn2D(
			Seat,
			CapsuleR,
			Placed,
			[](const FVector2D&) { return true; });

		TestTrue(TEXT("Return spot stays inside Emerald Reach playable rim"),
			CalyxPassage::IsInsideReachPlayableRim(Chosen, CapsuleR));
		TestTrue(TEXT("Return spot stands on solid plinth slab"),
			CalyxPassage::ExpectedReachReturnSurfaceZ(Chosen, -100.0) >= static_cast<double>(CalyxPassage::PlinthLowerTopZ));
		TestTrue(TEXT("Return spot clears center cradle (95cm + capsule)"),
			FVector2D::Distance(Chosen, Relay2D) >= 150.0);
		// Project onto Relay local +X (cos 198, sin 198) to ensure clearance from the stone ring plane (|LX| <= 105 cm).
		const FVector2D Delta = Chosen - Relay2D;
		const double LocalX = Delta.X * -0.9510565162951535 + Delta.Y * -0.3090169943749474;
		TestTrue(TEXT("Return spot clears stone ring arch plane (|LX| >= 155 cm)"),
			FMath::Abs(LocalX) >= 155.0);
		TestTrue(TEXT("Return spot clears BeaconC trunk"),
			FVector2D::Distance(Chosen, BeaconC2D) >= 100.0);
		TestTrue(TEXT("Return spot clears PennantB pole"),
			FVector2D::Distance(Chosen, PennantB2D) >= 100.0);

		for (const FVector2D& Existing : Placed)
		{
			TestTrue(TEXT("Simultaneous 20-player returns do not overlap"),
				FVector2D::Distance(Chosen, Existing) >= MinSep - 1e-2);
		}
		Placed.Add(Chosen);
	}

	// Collision search skips a blocked primary slot and picks another clear terrace slot
	const FVector2D BlockedPrimary = Placed[0];
	const FVector2D Fallback = CalyxPassage::SelectReachReturnSpawn2D(
		0,
		CapsuleR,
		TConstArrayView<FVector2D>(),
		[BlockedPrimary](const FVector2D& Pt) { return FVector2D::Distance(Pt, BlockedPrimary) > 10.0; });
	TestTrue(TEXT("Blocked primary return slot falls back to a different spot"),
		FVector2D::Distance(Fallback, BlockedPrimary) > 10.0);
	TestTrue(TEXT("Fallback return spot stays inside playable rim"),
		CalyxPassage::IsInsideReachPlayableRim(Fallback, CapsuleR));

	// Return facing looks outward toward Emerald Reach clearing (roughly -X, yaw near +-180)
	const FRotator ReturnRot = CalyxPassage::FacingReachClearing(FVector(3515.0, 365.0, 232.0));
	const FVector ReturnFwd = ReturnRot.Vector();
	TestTrue(TEXT("Return facing points west toward Emerald clearing"), ReturnFwd.X < -0.9);
	TestEqual(TEXT("Return actor pitch is flat"), ReturnRot.Pitch, 0.0, 1e-3);

	return true;
}

#endif
