#include "CalyxRescue.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
FCalRescuerEligibility MakeValidReviveCheck()
{
	FCalRescuerEligibility Check;
	Check.bSameActor = false;
	Check.bRescuerInFoundry = true;
	Check.bTargetInFoundry = true;
	Check.bRescuerAlive = true;
	Check.bRescuerConnected = true;
	Check.bRescuerAway = false;
	Check.bRescuerAlreadyRescuing = false;
	Check.bRescuerDodging = false;
	Check.bRescuerInCombat = false;
	Check.bTargetDowned = true;
	Check.bTargetConnected = true;
	Check.bTargetAway = false;
	Check.bTargetAlreadyBeingRevived = false;
	Check.bInRange = true;
	Check.bHasLineOfSight = true;
	return Check;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRescueGeometryAndSafeSpawnTest,
	"Calyx.Rescue.GeometryAndSafeSpawn",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRescueGeometryAndSafeSpawnTest::RunTest(const FString&)
{
	// Foundry bounds (center (180000,0,0), radius 2900, floor z=0)
	TestTrue(TEXT("Foundry center is inside Foundry"), CalyxRescue::IsInFoundry(FVector(180000.0, 0.0, 0.0)));
	TestTrue(TEXT("Foundry alcove is inside Foundry"), CalyxRescue::IsInFoundry(CalyxRescue::FoundryAlcoveCenter()));
	TestEqual(TEXT("Alcove X is 180000 - 2240"), CalyxRescue::FoundryAlcoveCenter().X, 177760.0, 1e-3);
	TestEqual(TEXT("Alcove Y is 0"), CalyxRescue::FoundryAlcoveCenter().Y, 0.0, 1e-3);
	TestEqual(TEXT("Alcove Z is 0"), CalyxRescue::FoundryAlcoveCenter().Z, 0.0, 1e-3);
	TestTrue(TEXT("Exact radius 2900 is inside Foundry"), CalyxRescue::IsInFoundry(FVector(182900.0, 0.0, 95.0)));
	TestFalse(TEXT("Outside radius 2900 is outside Foundry"), CalyxRescue::IsInFoundry(FVector(182901.0, 0.0, 95.0)));
	TestFalse(TEXT("Emerald Reach origin is outside Foundry"), CalyxRescue::IsInFoundry(FVector::ZeroVector));
	TestFalse(TEXT("Emerald Reach spawn is outside Foundry"), CalyxRescue::IsInFoundry(FVector(-900.0, -150.0, 95.0)));
	TestFalse(TEXT("Extreme vertical offset is outside Foundry"), CalyxRescue::IsInFoundry(FVector(180000.0, 0.0, 2500.0)));

	// Revive range (2.4 m = 240 cm)
	const FVector Anchor(180000.0, 0.0, 95.0);
	TestTrue(TEXT("240 cm is within revive range"), CalyxRescue::IsInReviveRange(Anchor, Anchor + FVector(240.0, 0.0, 0.0)));
	TestFalse(TEXT("241 cm is out of revive range"), CalyxRescue::IsInReviveRange(Anchor, Anchor + FVector(241.0, 0.0, 0.0)));
	TestFalse(TEXT("Vertical delta > 160 cm is out of revive range"), CalyxRescue::IsInReviveRange(Anchor, Anchor + FVector(50.0, 0.0, 180.0)));

	// Revived HP is strictly within 40-50%
	const int32 RevivedHp = CalyxRescue::ComputeRevivedHp(100);
	TestTrue(TEXT("Revived HP is between 40% and 50%"), RevivedHp >= 40 && RevivedHp <= 50);
	TestEqual(TEXT("Revived HP for MaxHp 100 is 45"), RevivedHp, 45);

	// Safe alcove facing points toward Foundry center (+X from west alcove)
	const FRotator Facing = CalyxRescue::FacingFoundryCenter(CalyxRescue::FoundryAlcoveCenter());
	TestEqual(TEXT("Alcove faces Foundry center along +X"), Facing.Yaw, 0.0, 0.1);
	TestEqual(TEXT("Alcove pitch is flat"), Facing.Pitch, 0.0, 1e-3);

	// 20-player simultaneous wipe: every seat lands strictly inside radius 2900 without overlapping
	TArray<FVector2D> Placed;
	const float CapsuleR = CalyxRescue::DefaultCapsuleRadiusCm;
	const double MinSep = static_cast<double>(2.0f * CapsuleR + CalyxRescue::SpawnPawnClearanceCm);
	const FVector2D Center2D(CalyxRescue::FoundryCenter.X, CalyxRescue::FoundryCenter.Y);

	for (uint8 Seat = 0; Seat < 20; ++Seat)
	{
		const FVector2D Chosen = CalyxRescue::SelectFoundrySafeSpawn2D(
			Seat,
			CapsuleR,
			Placed,
			[](const FVector2D&) { return true; });

		const double OuterEdge = FVector2D::Distance(Chosen, Center2D) + static_cast<double>(CapsuleR);
		TestTrue(TEXT("Seat spawn stays strictly within Foundry radius 2900"), OuterEdge < static_cast<double>(CalyxRescue::FoundryRadiusCm));

		for (const FVector2D& Existing : Placed)
		{
			TestTrue(TEXT("Simultaneous wipe spawns do not overlap"), FVector2D::Distance(Chosen, Existing) >= MinSep - 1e-2);
		}
		Placed.Add(Chosen);
	}

	// Collision search skips blocked primary slot and stays inside radius 2900
	const FVector2D BlockedPrimary = Placed[0];
	const FVector2D Fallback = CalyxRescue::SelectFoundrySafeSpawn2D(
		0,
		CapsuleR,
		TConstArrayView<FVector2D>(),
		[BlockedPrimary](const FVector2D& Pt) { return FVector2D::Distance(Pt, BlockedPrimary) > 10.0; });
	TestTrue(TEXT("Blocked primary slot yields a different clear slot"), FVector2D::Distance(Fallback, BlockedPrimary) > 10.0);
	TestTrue(TEXT("Fallback slot stays within Foundry spawn disk"), CalyxRescue::IsInsideFoundrySpawnDisk(Fallback, CapsuleR));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRescueEligibilityAndChannelRulesTest,
	"Calyx.Rescue.EligibilityAndChannelRules",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRescueEligibilityAndChannelRulesTest::RunTest(const FString&)
{
	// Valid baseline
	{
		const FCalRescuerEligibility Valid = MakeValidReviveCheck();
		TestEqual(TEXT("Valid pair can start revive"), CalyxRescue::ValidateStartRevive(Valid), ECalRescueBlockReason::None);
		TestEqual(TEXT("Valid pair can continue revive"), CalyxRescue::ValidateContinueRevive(Valid), ECalRescueBlockReason::None);
	}

	// No self-revive
	{
		FCalRescuerEligibility Check = MakeValidReviveCheck();
		Check.bSameActor = true;
		TestEqual(TEXT("No self revive"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::Self);
	}

	// No reviving across yard / outside Foundry
	{
		FCalRescuerEligibility Check = MakeValidReviveCheck();
		Check.bRescuerInFoundry = false;
		TestEqual(TEXT("Rescuer outside Foundry rejected"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::OutsideFoundry);

		Check = MakeValidReviveCheck();
		Check.bTargetInFoundry = false;
		TestEqual(TEXT("Target outside Foundry rejected"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::OutsideFoundry);
	}

	// No duplicates (target already being revived, or rescuer already reviving another ally)
	{
		FCalRescuerEligibility Check = MakeValidReviveCheck();
		Check.bTargetAlreadyBeingRevived = true;
		TestEqual(TEXT("Duplicate rescuer on same target rejected"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::TargetAlreadyBeingRevived);
		TestEqual(TEXT("Continue ignores duplicate flag for active pair"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::None);

		Check = MakeValidReviveCheck();
		Check.bRescuerAlreadyRescuing = true;
		TestEqual(TEXT("Rescuer already reviving rejected on start"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::RescuerAlreadyRescuing);
	}

	// No dodge, no combat, must stay in range and LOS
	{
		FCalRescuerEligibility Check = MakeValidReviveCheck();
		Check.bRescuerDodging = true;
		TestEqual(TEXT("Dodge blocks start"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::RescuerDodging);
		TestEqual(TEXT("Dodge cancels active channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::RescuerDodging);

		Check = MakeValidReviveCheck();
		Check.bRescuerInCombat = true;
		TestEqual(TEXT("Combat blocks start"), CalyxRescue::ValidateStartRevive(Check), ECalRescueBlockReason::RescuerInCombat);
		TestEqual(TEXT("Combat cancels active channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::RescuerInCombat);

		Check = MakeValidReviveCheck();
		Check.bInRange = false;
		TestEqual(TEXT("Leaving 2.4m range cancels channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::OutOfRange);

		Check = MakeValidReviveCheck();
		Check.bHasLineOfSight = false;
		TestEqual(TEXT("Losing LOS cancels channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::NoLineOfSight);
	}

	// Disconnect / away handling
	{
		FCalRescuerEligibility Check = MakeValidReviveCheck();
		Check.bRescuerAway = true;
		TestEqual(TEXT("Away rescuer cancels channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::RescuerDisconnectedOrAway);

		Check = MakeValidReviveCheck();
		Check.bRescuerConnected = false;
		TestEqual(TEXT("Disconnected rescuer cancels channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::RescuerDisconnectedOrAway);

		Check = MakeValidReviveCheck();
		Check.bTargetAway = true;
		TestEqual(TEXT("Away target cancels channel"), CalyxRescue::ValidateContinueRevive(Check), ECalRescueBlockReason::TargetDisconnectedOrAway);
	}

	// Viable Foundry ally check
	TestTrue(TEXT("Standing connected Foundry ally is viable"), CalyxRescue::IsViableFoundryAlly(false, true, true, true, false));
	TestFalse(TEXT("Self is not a viable ally"), CalyxRescue::IsViableFoundryAlly(true, true, true, true, false));
	TestFalse(TEXT("Emerald Reach friend is not a viable Foundry ally"), CalyxRescue::IsViableFoundryAlly(false, false, true, true, false));
	TestFalse(TEXT("Downed ally is not viable"), CalyxRescue::IsViableFoundryAlly(false, true, false, true, false));
	TestFalse(TEXT("Away/disconnected ally is not viable"), CalyxRescue::IsViableFoundryAlly(false, true, true, false, true));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRescueTimersWipeAndRecoveryTest,
	"Calyx.Rescue.TimersWipeAndRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRescueTimersWipeAndRecoveryTest::RunTest(const FString&)
{
	// 1. Solo wipe accelerates 20s downed timer to 4s immediately
	{
		double DownEnd = 30.0;
		bool bChanged = false;
		FCalRescueTiming State{ true, 10.0, 30.0, false, -1000.0, -1000.0 };

		const ECalDownedStepOutcome Step0 = CalyxRescue::EvaluateDownedStep(
			State, 10.0, true, false, ECalRescueBlockReason::None, false, DownEnd, bChanged);
		TestEqual(TEXT("Solo stays downed during 4s wipe window"), Step0, ECalDownedStepOutcome::StayDowned);
		TestTrue(TEXT("Solo DownEnd accelerated"), bChanged);
		TestEqual(TEXT("Solo DownEnd clamped to 14s"), DownEnd, 14.0, 1e-4);

		State.DownEndTime = DownEnd;
		TestEqual(TEXT("DownSecondsLeft at t=12 is 2s"), CalyxRescue::DownSecondsLeft(true, State.DownEndTime, 12.0), 2.0f, 1e-3f);
		TestEqual(TEXT("DownProgress01 at t=12 is 0.5"), CalyxRescue::DownProgress01(true, State.DownStartTime, State.DownEndTime, 12.0), 0.5f, 1e-3f);

		const ECalDownedStepOutcome StepEnd = CalyxRescue::EvaluateDownedStep(
			State, 14.0, true, false, ECalRescueBlockReason::None, false, DownEnd, bChanged);
		TestEqual(TEXT("Solo expires safely at 4s"), StepEnd, ECalDownedStepOutcome::ExpireSafeRespawn);
	}

	// 2. Group early wipe recovery shrinks remaining >4s down to 4s, never extends <4s
	{
		double NewEnd = 0.0;
		// Downed at t=10 (end 30), last standing ally wipes at t=16 -> shrinks to 20
		TestTrue(TEXT("Group wipe shrinks 14s remaining to 4s"),
			CalyxRescue::ComputeAcceleratedDownEnd(true, 30.0, 16.0, false, NewEnd));
		TestEqual(TEXT("Accelerated end is 20.0"), NewEnd, 20.0, 1e-4);

		// Already only 2s remaining at t=28 -> do not extend to 32
		TestFalse(TEXT("Wipe never extends <4s remaining"),
			CalyxRescue::ComputeAcceleratedDownEnd(true, 30.0, 28.0, false, NewEnd));
		TestEqual(TEXT("End stays 30.0"), NewEnd, 30.0, 1e-4);
	}

	// 3. 3s revive progress & completion (including exact boundary with 20s expiry)
	{
		FCalRescueTiming State{ true, 10.0, 30.0, true, 27.0, 30.0 };
		TestEqual(TEXT("Revive01 at start is 0"), CalyxRescue::ReviveProgress01(true, State.ReviveStartTime, State.ReviveEndTime, 27.0), 0.0f, 1e-4f);
		TestEqual(TEXT("Revive01 halfway is 0.5"), CalyxRescue::ReviveProgress01(true, State.ReviveStartTime, State.ReviveEndTime, 28.5), 0.5f, 1e-4f);
		TestEqual(TEXT("ReviveSecondsLeft halfway is 1.5s"), CalyxRescue::ReviveSecondsLeft(true, State.ReviveEndTime, 28.5), 1.5f, 1e-4f);

		double DownEnd = State.DownEndTime;
		bool bChanged = false;
		const ECalDownedStepOutcome Mid = CalyxRescue::EvaluateDownedStep(
			State, 28.5, true, true, ECalRescueBlockReason::None, true, DownEnd, bChanged);
		TestEqual(TEXT("Mid-channel stays downed"), Mid, ECalDownedStepOutcome::StayDowned);

		const ECalDownedStepOutcome Boundary = CalyxRescue::EvaluateDownedStep(
			State, 30.0, true, true, ECalRescueBlockReason::None, true, DownEnd, bChanged);
		TestEqual(TEXT("Exact boundary completion prioritizes revive"), Boundary, ECalDownedStepOutcome::CompleteRevive);
	}

	// 4. Late revive (<3s remaining) still caps downed window at 20s safe recovery
	{
		FCalRescueTiming State{ true, 10.0, 30.0, true, 28.0, 31.0 };
		double DownEnd = State.DownEndTime;
		bool bChanged = false;
		const ECalDownedStepOutcome Expired = CalyxRescue::EvaluateDownedStep(
			State, 30.0, true, true, ECalRescueBlockReason::None, true, DownEnd, bChanged);
		TestEqual(TEXT("20s cap triggers safe respawn even if late revive started"), Expired, ECalDownedStepOutcome::ExpireSafeRespawn);
	}

	// 5. Rescuer interruption (e.g., lost LOS or away) cancels channel and accelerates wipe if last ally
	{
		FCalRescueTiming State{ true, 10.0, 30.0, true, 12.0, 15.0 };
		double DownEnd = State.DownEndTime;
		bool bChanged = false;
		const ECalDownedStepOutcome Interrupted = CalyxRescue::EvaluateDownedStep(
			State, 13.0, true, true, ECalRescueBlockReason::RescuerDisconnectedOrAway, false, DownEnd, bChanged);
		TestEqual(TEXT("Interrupted revive cancels channel"), Interrupted, ECalDownedStepOutcome::CancelReviveOnly);
		TestTrue(TEXT("Losing last ally also accelerates wipe timer"), bChanged);
		TestEqual(TEXT("DownEnd accelerated to 17.0"), DownEnd, 17.0, 1e-4);
	}

	// 6. Leaving Foundry while downed falls back cleanly without teleporting back to Foundry
	{
		FCalRescueTiming State{ true, 10.0, 30.0, false, -1000.0, -1000.0 };
		double DownEnd = State.DownEndTime;
		bool bChanged = false;
		const ECalDownedStepOutcome Left = CalyxRescue::EvaluateDownedStep(
			State, 15.0, false, false, ECalRescueBlockReason::None, false, DownEnd, bChanged);
		TestEqual(TEXT("Leaving Foundry falls back to non-Foundry respawn"), Left, ECalDownedStepOutcome::LeftFoundryFallbackRespawn);
	}

	// 7. Reconnect continuity on same pawn: absolute synced timestamps preserve remaining window
	{
		const double DownStart = 100.0;
		const double DownEnd = 120.0;
		TestEqual(TEXT("Before brief disconnect (t=105): 15s left"), CalyxRescue::DownSecondsLeft(true, DownEnd, 105.0), 15.0f, 1e-3f);
		TestEqual(TEXT("Before brief disconnect (t=105): 25% elapsed"), CalyxRescue::DownProgress01(true, DownStart, DownEnd, 105.0), 0.25f, 1e-3f);
		TestEqual(TEXT("After returning on same pawn (t=111): 9s left"), CalyxRescue::DownSecondsLeft(true, DownEnd, 111.0), 9.0f, 1e-3f);
		TestEqual(TEXT("After returning on same pawn (t=111): 55% elapsed"), CalyxRescue::DownProgress01(true, DownStart, DownEnd, 111.0), 0.55f, 1e-3f);
		TestEqual(TEXT("Inactive revive reports 0 progress"), CalyxRescue::ReviveProgress01(false, 105.0, 108.0, 106.5), 0.0f, 1e-4f);
	}

	return true;
}

#endif
