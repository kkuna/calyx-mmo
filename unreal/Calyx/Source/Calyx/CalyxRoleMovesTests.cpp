#include "CalyxRoleMoveRules.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRoleMovesActionOwnershipTest,
	"Calyx.RoleMoves.ActionOwnershipAndClassification",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoleMovesActionOwnershipTest::RunTest(const FString& Parameters)
{
	int32 MoveOwnerCount = 0;
	int32 SupportCount = 0;

	for (int32 Raw = 0; Raw < CalyxWeapons::ActionCount; ++Raw)
	{
		const ECalAction Act = static_cast<ECalAction>(Raw);
		const bool bMoveOwner = CalyxRoleMoveRules::IsMoveOwnerAction(Act);
		const bool bSupport = CalyxRoleMoveRules::IsSupportAction(Act);

		TestFalse(TEXT("No action belongs to both Move owner and Support owner"), bMoveOwner && bSupport);

		if (Raw < static_cast<int32>(ECalAction::MaulSwing))
		{
			TestFalse(TEXT("Legacy Spear/Bow/None action excluded from Move owner"), bMoveOwner);
			TestFalse(TEXT("Legacy Spear/Bow/None action excluded from Support owner"), bSupport);
		}
		else
		{
			TestTrue(TEXT("Every Part 8 action belongs to exactly Move or Support owner"), bMoveOwner || bSupport);
		}

		if (bMoveOwner) ++MoveOwnerCount;
		if (bSupport) ++SupportCount;
	}

	TestEqual(TEXT("Exactly 14 actions owned by CalyxRoleMoves"), MoveOwnerCount, 14);
	TestEqual(TEXT("Exactly 4 actions owned by Support"), SupportCount, 4);

	// Spot-check Mender split: MenderBolt and Mark go to Move owner; HealBeam, Circle, Purge, Beacon go to Support.
	TestTrue(TEXT("MenderBolt owned by Move"), CalyxRoleMoveRules::IsMoveOwnerAction(ECalAction::MenderBolt));
	TestTrue(TEXT("Mark owned by Move"), CalyxRoleMoveRules::IsMoveOwnerAction(ECalAction::Mark));
	TestTrue(TEXT("Overdrive owned by Move (no-op)"), CalyxRoleMoveRules::IsMoveOwnerAction(ECalAction::Overdrive));
	TestTrue(TEXT("HealBeam owned by Support"), CalyxRoleMoveRules::IsSupportAction(ECalAction::HealBeam));
	TestTrue(TEXT("Circle owned by Support"), CalyxRoleMoveRules::IsSupportAction(ECalAction::Circle));
	TestTrue(TEXT("Purge owned by Support"), CalyxRoleMoveRules::IsSupportAction(ECalAction::Purge));
	TestTrue(TEXT("Beacon owned by Support"), CalyxRoleMoveRules::IsSupportAction(ECalAction::Beacon));

	// Out-of-range enum rejected cleanly.
	const ECalAction OutOfRange = static_cast<ECalAction>(CalyxWeapons::ActionCount + 5);
	TestFalse(TEXT("Out-of-range action rejected by Move owner"), CalyxRoleMoveRules::IsMoveOwnerAction(OutOfRange));
	TestFalse(TEXT("Out-of-range action rejected by Support owner"), CalyxRoleMoveRules::IsSupportAction(OutOfRange));

	// Overdrive applies strictly to Maul offensive actions (never Overdrive itself or Pulse/Mender).
	TestTrue(TEXT("MaulSwing is Maul offensive"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::MaulSwing));
	TestTrue(TEXT("MaulSmash is Maul offensive"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::MaulSmash));
	TestTrue(TEXT("Cleave is Maul offensive"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::Cleave));
	TestTrue(TEXT("Whirlwind is Maul offensive"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::Whirlwind));
	TestTrue(TEXT("Leap is Maul offensive"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::Leap));
	TestFalse(TEXT("Overdrive buff is not Maul offensive hit"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::Overdrive));
	TestFalse(TEXT("PulseBolt is not Maul offensive"), CalyxRoleMoveRules::IsMaulOffensiveAction(ECalAction::PulseBolt));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRoleMovesChargeAndOverdriveTest,
	"Calyx.RoleMoves.ChargeAndOverdriveScaling",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoleMovesChargeAndOverdriveTest::RunTest(const FString& Parameters)
{
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	const float Inf = std::numeric_limits<float>::infinity();

	TestEqual(TEXT("NaN charge sanitizes to 0"), CalyxRoleMoveRules::SanitizeChargeAlpha(NaN), 0.f, 1e-6f);
	TestEqual(TEXT("Inf charge sanitizes to 0"), CalyxRoleMoveRules::SanitizeChargeAlpha(Inf), 0.f, 1e-6f);
	TestEqual(TEXT("Negative charge clamps to 0"), CalyxRoleMoveRules::SanitizeChargeAlpha(-0.4f), 0.f, 1e-6f);
	TestEqual(TEXT("Over-1 charge clamps to 1"), CalyxRoleMoveRules::SanitizeChargeAlpha(1.8f), 1.f, 1e-6f);

	// Fallback EvalChargedDamage monotonic and bounded.
	TestEqual(TEXT("Zero damage stays 0"), CalyxRoleMoveRules::EvalChargedDamage(0, 1.f), 0);
	const int32 MinCharged = CalyxRoleMoveRules::EvalChargedDamage(80, 0.f);
	const int32 MidCharged = CalyxRoleMoveRules::EvalChargedDamage(80, 0.5f);
	const int32 FullCharged = CalyxRoleMoveRules::EvalChargedDamage(80, 1.f);
	TestEqual(TEXT("0% charge is 50% of 80"), MinCharged, 40);
	TestEqual(TEXT("50% charge is 75% of 80"), MidCharged, 60);
	TestEqual(TEXT("100% charge is 100% of 80"), FullCharged, 80);

	// Data-table charge evaluators match Weapons.json ranges.
	TestEqual(TEXT("MaulSmash tap damage"), CalyxWeapons::EvalMaulSmashDamage(0.f), CalyxWeapons::Maul().Charge.MinDamage);
	TestEqual(TEXT("MaulSmash full damage"), CalyxWeapons::EvalMaulSmashDamage(1.f), CalyxWeapons::Maul().Charge.MaxDamage);
	TestTrue(TEXT("MaulSmash full > tap"), CalyxWeapons::EvalMaulSmashDamage(1.f) > CalyxWeapons::EvalMaulSmashDamage(0.f));

	TestEqual(TEXT("PulseLob tap damage"), CalyxWeapons::EvalPulseLobDamage(0.f), CalyxWeapons::Pulse().Charge.MinDamage);
	TestEqual(TEXT("PulseLob full damage"), CalyxWeapons::EvalPulseLobDamage(1.f), CalyxWeapons::Pulse().Charge.MaxDamage);
	TestEqual(TEXT("PulseLob tap radius"), CalyxWeapons::EvalPulseLobRadiusCm(0.f), CalyxWeapons::Pulse().Charge.MinRadiusCm, 1e-3f);
	TestEqual(TEXT("PulseLob full radius"), CalyxWeapons::EvalPulseLobRadiusCm(1.f), CalyxWeapons::Pulse().Charge.MaxRadiusCm, 1e-3f);

	// Overdrive flat shock damage bonus only applies when active and positive.
	const int32 Bonus = CalyxWeapons::Maul().Overdrive.BonusShockDamage;
	TestTrue(TEXT("Overdrive bonus shock damage is positive"), Bonus > 0);
	TestEqual(TEXT("Inactive Overdrive adds nothing"), CalyxRoleMoveRules::ApplyOverdriveBonus(36, false, Bonus), 36);
	TestEqual(TEXT("Active Overdrive adds BonusShockDamage"), CalyxRoleMoveRules::ApplyOverdriveBonus(36, true, Bonus), 36 + Bonus);
	TestEqual(TEXT("Zero base damage stays zero under Overdrive"), CalyxRoleMoveRules::ApplyOverdriveBonus(0, true, Bonus), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRoleMovesArenaAndAlcoveSafetyTest,
	"Calyx.RoleMoves.ArenaAndAlcoveSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoleMovesArenaAndAlcoveSafetyTest::RunTest(const FString& Parameters)
{
	const FVector ReachA(300.0, 0.0, 0.0);
	const FVector ReachB(950.0, 220.0, 10.0);
	const FVector FoundryCenter = BellowBullRules::DefaultArenaCenter();
	const FVector FoundryFightPos = FoundryCenter + FVector(0.0, 300.0, 0.0);
	const FVector FoundryBossPos = FoundryCenter + BellowBullRules::HomeOffset();
	const FVector FoundryAlcovePos = FoundryCenter + BellowBullRules::ArrivalOffset();
	const FVector NaNVec(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0);

	// Same combat space enforcement across the Foundry threshold.
	TestTrue(TEXT("Two Reach points share combat space"), CalyxRoleMoveRules::AreInSameCombatSpace(ReachA, ReachB));
	TestTrue(TEXT("Two Foundry points share combat space"), CalyxRoleMoveRules::AreInSameCombatSpace(FoundryFightPos, FoundryBossPos));
	TestFalse(TEXT("Reach and Foundry do not share combat space"), CalyxRoleMoveRules::AreInSameCombatSpace(ReachA, FoundryFightPos));
	TestFalse(TEXT("NaN rejected by combat space check"), CalyxRoleMoveRules::AreInSameCombatSpace(NaNVec, ReachA));

	// Foundry alcove safety: attackers/pools inside the safe arrival alcove cannot engage the Bull.
	TestTrue(TEXT("Active yard position can engage Bull"), CalyxRoleMoveRules::CanEngageFoundryActor(FoundryFightPos, FoundryCenter));
	TestFalse(TEXT("Arrival alcove position blocked from engaging Bull"), CalyxRoleMoveRules::CanEngageFoundryActor(FoundryAlcovePos, FoundryCenter));
	TestFalse(TEXT("Reach position blocked from engaging Bull"), CalyxRoleMoveRules::CanEngageFoundryActor(ReachA, FoundryCenter));

	// Area center safety for Blaze / PulseLob / Cryo Nova.
	TestTrue(TEXT("Reach area within cast range allowed"), CalyxRoleMoveRules::IsAreaCenterSafeForCaster(ReachA, ReachB, 2000.f));
	TestFalse(TEXT("Reach area beyond cast range rejected"), CalyxRoleMoveRules::IsAreaCenterSafeForCaster(ReachA, ReachA + FVector(3000.0, 0.0, 0.0), 2000.f));
	TestTrue(TEXT("Foundry yard-to-yard area allowed"), CalyxRoleMoveRules::IsAreaCenterSafeForCaster(FoundryFightPos, FoundryBossPos, 2000.f));
	TestFalse(TEXT("Foundry alcove-to-yard area rejected"), CalyxRoleMoveRules::IsAreaCenterSafeForCaster(FoundryAlcovePos, FoundryFightPos, 3000.f));
	TestFalse(TEXT("Foundry yard-to-alcove area rejected"), CalyxRoleMoveRules::IsAreaCenterSafeForCaster(FoundryFightPos, FoundryAlcovePos, 3000.f));
	TestFalse(TEXT("Cross-threshold area rejected"), CalyxRoleMoveRules::IsAreaCenterSafeForCaster(ReachA, FoundryFightPos, 300000.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRoleMovesGeometryAndEpochTest,
	"Calyx.RoleMoves.ConeCylinderAndEpochGuards",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoleMovesGeometryAndEpochTest::RunTest(const FString& Parameters)
{
	const FVector Origin(0.0, 0.0, 42.0);
	const FVector Forward(1.0, 0.0, 0.0);

	// Horizontal cone checks (MaulSwing / MaulSmash / Cleave).
	TestTrue(TEXT("Directly ahead within reach hits cone"),
		CalyxRoleMoveRules::IsWithinHorizontalCone(Origin, Forward, FVector(300.0, 0.0, 60.0), 80.f, 310.f, 55.f));
	TestTrue(TEXT("Point-blank overlapping target behind angle still hits"),
		CalyxRoleMoveRules::IsWithinHorizontalCone(Origin, Forward, FVector(-40.0, 0.0, 50.0), 80.f, 310.f, 55.f));
	TestFalse(TEXT("Target behind caster outside body radius misses cone"),
		CalyxRoleMoveRules::IsWithinHorizontalCone(Origin, Forward, FVector(-200.0, 0.0, 50.0), 80.f, 310.f, 55.f));
	TestFalse(TEXT("Target beyond Reach + BodyRadius misses cone"),
		CalyxRoleMoveRules::IsWithinHorizontalCone(Origin, Forward, FVector(450.0, 0.0, 50.0), 80.f, 310.f, 55.f));
	TestFalse(TEXT("Target too high above melee vertical cap misses cone"),
		CalyxRoleMoveRules::IsWithinHorizontalCone(Origin, Forward, FVector(200.0, 0.0, 400.0), 80.f, 310.f, 55.f));

	// Cylinder area checks (Whirlwind / Leap / Blaze / Nova / PulseLob).
	TestTrue(TEXT("Inside cylinder radius hits"),
		CalyxRoleMoveRules::IsWithinCylinderArea(FVector::ZeroVector, FVector(350.0, 100.0, 100.0), 85.f, 400.f));
	TestFalse(TEXT("Outside cylinder radius misses"),
		CalyxRoleMoveRules::IsWithinCylinderArea(FVector::ZeroVector, FVector(520.0, 0.0, 50.0), 85.f, 400.f));
	TestFalse(TEXT("Outside cylinder vertical cap misses"),
		CalyxRoleMoveRules::IsWithinCylinderArea(FVector::ZeroVector, FVector(100.0, 0.0, 320.0), 85.f, 400.f, 220.f));

	// Epoch guard against same-spawn revived/respawned machines in lingering Blaze pools.
	TestTrue(TEXT("Fresh machine entering pool is allowed"), CalyxRoleMoveRules::IsEpochAllowedForPool(1u, false, 0u));
	TestTrue(TEXT("Same-epoch machine remains allowed"), CalyxRoleMoveRules::IsEpochAllowedForPool(3u, true, 3u));
	TestFalse(TEXT("Respawned machine with incremented epoch is rejected"), CalyxRoleMoveRules::IsEpochAllowedForPool(4u, true, 3u));
	TestFalse(TEXT("Zero epoch is rejected"), CalyxRoleMoveRules::IsEpochAllowedForPool(0u, false, 0u));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxRoleMovesBlazeAndBeamBoundsTest,
	"Calyx.RoleMoves.BlazePoolAndBeamBounds",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxRoleMovesBlazeAndBeamBoundsTest::RunTest(const FString& Parameters)
{
	// The live table reaches the pool unchanged.
	const CalyxRoleMoveRules::FBlazePoolSpec LiveBlaze =
		CalyxRoleMoveRules::ComputeBlazePoolSpec(CalyxWeapons::Get(ECalAction::Blaze), CalyxWeapons::Pulse().Blaze);
	TestEqual(TEXT("Blaze radius"), LiveBlaze.RadiusCm, CalyxWeapons::Get(ECalAction::Blaze).RadiusCm, 1e-3f);
	TestEqual(TEXT("Blaze tick damage"), LiveBlaze.TickDamage, CalyxWeapons::Pulse().Blaze.PoolTickDamage);
	TestEqual(TEXT("Blaze tick interval"), LiveBlaze.IntervalSec, CalyxWeapons::Pulse().Blaze.PoolTickIntervalSec, 1e-3f);
	TestEqual(TEXT("Blaze tick count"), LiveBlaze.TickCount, CalyxWeapons::Pulse().Blaze.PoolTicks);

	// Pathological tuning inputs must NEVER allow per-frame ticking or unbounded tick storms.
	FCalMove BadMove;
	BadMove.Damage = 20;
	BadMove.BurnIntervalSec = 0.001f;
	BadMove.BurnTicks = 9999;
	FCalPulseBlaze BadBlaze;
	BadBlaze.PoolTickDamage = 10;
	BadBlaze.PoolTickIntervalSec = 0.001f;
	BadBlaze.PoolTicks = 9999;
	const CalyxRoleMoveRules::FBlazePoolSpec SafeBlaze = CalyxRoleMoveRules::ComputeBlazePoolSpec(BadMove, BadBlaze);
	TestTrue(TEXT("Blaze interval clamped >= MinBlazePoolIntervalSec"), SafeBlaze.IntervalSec >= CalyxRoleMoveRules::MinBlazePoolIntervalSec);
	TestTrue(TEXT("Blaze ticks clamped <= MaxBlazePoolTicks"), SafeBlaze.TickCount <= CalyxRoleMoveRules::MaxBlazePoolTicks);

	// The live table reaches the beam unchanged. It sweeps half its width to each side.
	const CalyxRoleMoveRules::FBeamSpec LiveBeam =
		CalyxRoleMoveRules::ComputeBeamSpec(CalyxWeapons::Get(ECalAction::Beam), CalyxWeapons::Pulse().Beam);
	TestEqual(TEXT("Beam range"), LiveBeam.RangeCm, CalyxWeapons::Pulse().Beam.RangeCm, 1e-3f);
	TestEqual(TEXT("Beam sweep radius"), LiveBeam.SweepRadiusCm, CalyxWeapons::Pulse().Beam.WidthCm * 0.5f, 1e-3f);
	TestEqual(TEXT("Beam max pierced targets"), LiveBeam.MaxPiercedTargets, CalyxRoleMoveRules::MaxBeamPiercedTargets);

	// Flight timing clamps cleanly for zero/NaN speed and large distances.
	TestEqual(TEXT("Zero speed returns minimum flight"), CalyxRoleMoveRules::ComputeFlightSeconds(1000.f, 0.f), CalyxRoleMoveRules::MinProjectileFlightSec, 1e-5f);
	TestEqual(TEXT("Huge distance clamps to max flight"), CalyxRoleMoveRules::ComputeFlightSeconds(500000.f, 1000.f), CalyxRoleMoveRules::MaxProjectileFlightSec, 1e-5f);
	TestEqual(TEXT("Normal bolt flight 3400cm at 3400cm/s = 1.0s"), CalyxRoleMoveRules::ComputeFlightSeconds(3400.f, 3400.f), 1.0f, 1e-4f);

	return true;
}

#endif
