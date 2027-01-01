#include "CalyxSupportComponent.h"
#include "CalyxRescue.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
FCalyxSupportTargetCheck MakeValidTargetCheck(bool bSameActor = false, bool bDowned = false)
{
	FCalyxSupportTargetCheck Check;
	Check.bSameActor = bSameActor;
	Check.bCasterCanAct = true;
	Check.bTargetEnteredWorld = true;
	Check.bTargetConnected = true;
	Check.bTargetAway = false;
	Check.bAllied = true;
	Check.bSameFoundrySide = true;
	Check.bTargetAlive = !bDowned;
	Check.bTargetDowned = bDowned;
	Check.bInRange = true;
	Check.bHasLineOfSight = true;
	return Check;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSupportHealingAndThreatRulesTest,
	"Calyx.Support.HealingAndThreatRules",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSupportHealingAndThreatRulesTest::RunTest(const FString&)
{
	// 1. Heal scaling and sanitization
	TestEqual(TEXT("Base heal at 1.0x"), CalyxSupportRules::ComputeHealAmount(12, 1.0f, 1.0f), 12);
	TestEqual(TEXT("Light + Mending coil 1.25x"), CalyxSupportRules::ComputeHealAmount(12, 1.25f, 1.0f), 15);
	TestEqual(TEXT("Corrupted 0.65x reduces 20 -> 13"), CalyxSupportRules::ComputeHealAmount(20, 1.0f, CalyxSupportRules::CorruptHealReceivedMultiplier), 13);
	TestEqual(TEXT("NaN scale falls back to 1.0x"), CalyxSupportRules::ComputeHealAmount(12, std::numeric_limits<float>::quiet_NaN(), 1.0f), 12);
	TestEqual(TEXT("Negative scale falls back to 1.0x"), CalyxSupportRules::ComputeHealAmount(12, -2.0f, 1.0f), 12);
	TestEqual(TEXT("Zero base heal yields 0"), CalyxSupportRules::ComputeHealAmount(0, 1.5f, 1.0f), 0);

	// 2. Effective HP restoration: caps at MaxHp, no overheal, NEVER revives downed/dead (Hp <= 0)
	TestEqual(TEXT("Normal restore 60 + 15 -> 15"), CalyxSupportRules::ComputeEffectiveRestore(60, 100, 15), 15);
	TestEqual(TEXT("Clamped restore 92 + 15 -> 8"), CalyxSupportRules::ComputeEffectiveRestore(92, 100, 15), 8);
	TestEqual(TEXT("Full HP produces 0 overheal"), CalyxSupportRules::ComputeEffectiveRestore(100, 100, 15), 0);
	TestEqual(TEXT("Downed/dead (Hp=0) refuses healing"), CalyxSupportRules::ComputeEffectiveRestore(0, 100, 45), 0);
	TestEqual(TEXT("Negative Hp refuses healing"), CalyxSupportRules::ComputeEffectiveRestore(-5, 100, 45), 0);

	// 3. Threat recording guard: only positive allied HP restoration (no self, no overheal)
	TestTrue(TEXT("Allied real restore records threat"), CalyxSupportRules::ShouldRecordHealingThreat(12, false));
	TestFalse(TEXT("Self heal never records threat"), CalyxSupportRules::ShouldRecordHealingThreat(12, true));
	TestFalse(TEXT("Zero overheal never records threat"), CalyxSupportRules::ShouldRecordHealingThreat(0, false));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSupportAilmentsCleanseAndBoundsTest,
	"Calyx.Support.AilmentsCleanseAndBounds",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSupportAilmentsCleanseAndBoundsTest::RunTest(const FString&)
{
	// 1. Enemy attack -> ailment mapping (preserves baseline TrainingDummy, Hound, Sower, Bull physical hits)
	TestEqual(TEXT("Bull Sweep (1) applies Burn"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::BellowBull, 1), ECalSupportAilment::Burn);
	TestEqual(TEXT("Bull Rush (2) applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::BellowBull, 2), ECalSupportAilment::None);
	TestEqual(TEXT("Bull Smash (3) applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::BellowBull, 3), ECalSupportAilment::None);
	TestEqual(TEXT("Bull Pressure (4) applies Corrupt"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::BellowBull, 4), ECalSupportAilment::Corrupt);
	TestEqual(TEXT("Fanear Focused Pulse (1) applies Shock"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::Fanear, 1), ECalSupportAilment::Shock);
	TestEqual(TEXT("Fanear Close Lunge (2) applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::Fanear, 2), ECalSupportAilment::None);
	TestEqual(TEXT("Sower Plow Charge (1) applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::Sower, 1), ECalSupportAilment::None);
	TestEqual(TEXT("Scrap-Hound Swipe (1) applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::Hound, 1), ECalSupportAilment::None);
	TestEqual(TEXT("Scrap-Hound Swipe (2) applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::Hound, 2), ECalSupportAilment::None);
	TestEqual(TEXT("Training Dummy pulse applies None"), CalyxSupportRules::ClassifyIncomingAilment(ECalSupportEnemyKind::TrainingDummy, 0), ECalSupportAilment::None);

	// 2. Bounded Burn DoT: 4 ticks x 3 HP = 12 HP max, then expires cleanly
	{
		FCalSupportStatusRep Status;
		FCalyxSupportAilmentTickTimers Timers;
		TestTrue(TEXT("Apply Burn at t=10"), CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 10.0));
		TestTrue(TEXT("Burning at t=10.5"), CalyxSupportRules::IsBurning(Status, 10.5));
		TestFalse(TEXT("Not Shocked"), CalyxSupportRules::IsShocked(Status, 10.5));
		TestFalse(TEXT("Not Corrupted"), CalyxSupportRules::IsCorrupted(Status, 10.5));

		int32 Hp = 100;
		int32 TotalLoss = 0;
		for (int32 Step = 1; Step <= 10; ++Step)
		{
			const double T = 10.0 + Step * 0.5;
			int32 ShieldAbs = 0;
			const int32 Loss = CalyxSupportRules::StepAilmentTicks(Status, Timers, T, false, Hp, ShieldAbs);
			Hp -= Loss;
			TotalLoss += Loss;
		}
		const FCalSupportStatusRep BeforeExpiry = Status;
		TestEqual(TEXT("Total Burn damage bounded to 12 HP"), TotalLoss, 12);
		TestEqual(TEXT("Hp after full Burn is 88"), Hp, 88);
		TestFalse(TEXT("Burn expired by t=15"), CalyxSupportRules::IsBurning(Status, 15.0));

		// Natural expiry does not mutate Status (zero expiry net traffic) and re-apply works cleanly
		int32 DummyAbs = 0;
		TestEqual(TEXT("Extra step after expiry deals 0"), CalyxSupportRules::StepAilmentTicks(Status, Timers, 15.5, false, Hp, DummyAbs), 0);
		TestTrue(TEXT("Status unchanged across natural expiry"), Status == BeforeExpiry);
		TestTrue(TEXT("Re-apply Burn after expiry succeeds"), CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 50.0));
		TestTrue(TEXT("Re-applied Burn active at t=50.5"), CalyxSupportRules::IsBurning(Status, 50.5));
		TestEqual(TEXT("Re-applied Burn ticks 3 at t=51.0"), CalyxSupportRules::StepAilmentTicks(Status, Timers, 51.0, false, Hp, DummyAbs), 3);
	}

	// 3. Non-lethal 1 HP floor (ailment ticks never surprise-kill/down an escaped player)
	{
		FCalSupportStatusRep Status;
		FCalyxSupportAilmentTickTimers Timers;
		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 20.0);
		int32 ShieldAbs = 0;
		const int32 LossAt2 = CalyxSupportRules::StepAilmentTicks(Status, Timers, 21.0, false, 2, ShieldAbs);
		TestEqual(TEXT("At 2 HP, 3-damage Burn tick stops at 1 HP"), LossAt2, 1);
		const int32 LossAt1 = CalyxSupportRules::StepAilmentTicks(Status, Timers, 22.0, false, 1, ShieldAbs);
		TestEqual(TEXT("At 1 HP, Burn deals 0"), LossAt1, 0);
	}

	// 4. Protected / safe alcove suppresses ailment tick damage
	{
		FCalSupportStatusRep Status;
		FCalyxSupportAilmentTickTimers Timers;
		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 30.0);
		int32 ShieldAbs = 0;
		const int32 LossProtected = CalyxSupportRules::StepAilmentTicks(Status, Timers, 31.0, true, 50, ShieldAbs);
		TestEqual(TEXT("Invulnerable / safe alcove takes 0 Burn tick damage"), LossProtected, 0);
	}

	// 5. Corrupt reduces healing received; Shock reduces new shield gain; Purge cleanses all before burst heal
	{
		FCalSupportStatusRep Status;
		FCalyxSupportAilmentTickTimers Timers;
		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 40.0);
		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Shock, 40.0);
		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Corrupt, 40.0);

		TestEqual(TEXT("Corrupted healing multiplier is 0.65"), CalyxSupportRules::HealingReceivedMultiplier(Status, 40.5), CalyxSupportRules::CorruptHealReceivedMultiplier, 1e-4f);
		TestEqual(TEXT("Shocked shield multiplier is 0.75"), CalyxSupportRules::ShieldGainMultiplier(Status, 40.5), CalyxSupportRules::ShockShieldGainMultiplier, 1e-4f);

		const uint8 CleansedMask = CalyxSupportRules::CleanseAllAilments(Status, Timers, 40.5);
		const uint8 ExpectedMask = CalyxSupportRules::AilmentBitBurn | CalyxSupportRules::AilmentBitShock | CalyxSupportRules::AilmentBitCorrupt;
		TestEqual(TEXT("Purge reports all 3 ailments cleansed"), CleansedMask, ExpectedMask);
		TestFalse(TEXT("No ailment active after Purge"), CalyxSupportRules::HasAnyAilment(Status, 40.5));
		TestEqual(TEXT("Healing multiplier restored to 1.0 immediately for Purge burst"), CalyxSupportRules::HealingReceivedMultiplier(Status, 40.5), 1.0f, 1e-4f);
		TestEqual(TEXT("Cleanse serial bumped"), static_cast<int32>(Status.CleanseSerial), 1);

		// Second cleanse on clean player does not re-bump serial
		const uint8 SecondMask = CalyxSupportRules::CleanseAllAilments(Status, Timers, 41.0);
		TestEqual(TEXT("Second cleanse reports 0"), static_cast<int32>(SecondMask), 0);
		TestEqual(TEXT("Cleanse serial unchanged"), static_cast<int32>(Status.CleanseSerial), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSupportShieldBeaconAndRescueTest,
	"Calyx.Support.ShieldBeaconAndRescue",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSupportShieldBeaconAndRescueTest::RunTest(const FString&)
{
	// 1. Timed shield absorbs a full hit (returning 0 so rescue is NOT interrupted), then depletes on a 2nd heavy hit
	{
		FCalSupportStatusRep Status;
		TestTrue(TEXT("Apply 55 HP shield for 6s"), CalyxSupportRules::ApplyShield(Status, 55, 6.0f, 100.0));
		TestEqual(TEXT("Active shield is 55"), CalyxSupportRules::ActiveShield(Status, 101.0), 55);
		TestEqual(TEXT("Shield remaining is 5s"), CalyxSupportRules::ShieldRemaining(Status, 101.0), 5.0f, 1e-3f);

		int32 Absorbed1 = 0;
		const int32 Rem1 = CalyxSupportRules::AbsorbDamage(Status, 40, 101.5, Absorbed1);
		TestEqual(TEXT("First 40-dmg smash fully absorbed"), Rem1, 0);
		TestEqual(TEXT("Absorbed amount is 40"), Absorbed1, 40);
		TestEqual(TEXT("15 shield remains"), CalyxSupportRules::ActiveShield(Status, 101.5), 15);

		int32 Absorbed2 = 0;
		const int32 Rem2 = CalyxSupportRules::AbsorbDamage(Status, 40, 102.0, Absorbed2);
		TestEqual(TEXT("Second 40-dmg hit breaks through for 25"), Rem2, 25);
		TestEqual(TEXT("Absorbed remaining 15"), Absorbed2, 15);
		TestEqual(TEXT("Shield depleted to 0"), CalyxSupportRules::ActiveShield(Status, 102.0), 0);
	}

	// 2. Shield expires automatically on clock without timer; never stacks above cap
	{
		FCalSupportStatusRep Status;
		CalyxSupportRules::ApplyShield(Status, 55, 6.0f, 100.0);
		CalyxSupportRules::ApplyShield(Status, 55, 6.0f, 101.0);
		TestEqual(TEXT("Repeated cast refreshes without additive stacking"), CalyxSupportRules::ActiveShield(Status, 101.5), 55);

		TestEqual(TEXT("Expired shield at t=107.1 reports 0"), CalyxSupportRules::ActiveShield(Status, 107.1), 0);
		int32 Absorbed = 0;
		const int32 Rem = CalyxSupportRules::AbsorbDamage(Status, 24, 107.1, Absorbed);
		TestEqual(TEXT("Expired shield absorbs 0"), Absorbed, 0);
		TestEqual(TEXT("Full 24 damage passes through after expiry"), Rem, 24);
	}

	// 3. Shield absorbs Burn tick cleanly before HP
	{
		FCalSupportStatusRep Status;
		FCalyxSupportAilmentTickTimers Timers;
		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 200.0);
		CalyxSupportRules::ApplyShield(Status, 20, 6.0f, 200.0);
		int32 ShieldAbs = 0;
		const int32 HpLoss = CalyxSupportRules::StepAilmentTicks(Status, Timers, 201.0, false, 80, ShieldAbs);
		TestEqual(TEXT("Burn tick absorbed by shield -> 0 HP loss"), HpLoss, 0);
		TestEqual(TEXT("Shield absorbed 3 Burn damage"), ShieldAbs, 3);
		TestEqual(TEXT("Shield now 17"), CalyxSupportRules::ActiveShield(Status, 201.0), 17);
	}

	// 4. Beacon speeds up proximity F rescue (3.0s -> 1.5s), preserves 3.0s baseline when inactive/expired, never stacks
	{
		FCalSupportStatusRep Status;
		const int32 Base = CalyxRescue::ComputeRevivedHp(100);
		TestEqual(TEXT("No Beacon preserves ordinary revival HP"), CalyxSupportRules::RevivedHp(100, false), Base);
		TestEqual(TEXT("Active Beacon gives 15 HP on completion"), CalyxSupportRules::RevivedHp(100, true), Base + 15);
		TestEqual(TEXT("Beacon bonus cannot overheal"), CalyxSupportRules::RevivedHp(10, true), 10);
		TestEqual(TEXT("No beacon preserves exact 3.0s baseline rescue"), CalyxSupportRules::RescueDuration(3.0f, Status, 300.0), 3.0f, 1e-4f);

		TestTrue(TEXT("Apply Beacon for 10s"), CalyxSupportRules::ApplyBeacon(Status, 10.0f, 300.0));
		TestEqual(TEXT("Beacon remaining at t=302 is 8s"), CalyxSupportRules::BeaconRemaining(Status, 302.0), 8.0f, 1e-3f);
		TestEqual(TEXT("Active beacon halves 3.0s rescue to 1.5s"), CalyxSupportRules::RescueDuration(3.0f, Status, 302.0), 1.5f, 1e-4f);

		// Re-applying beacon extends duration but never stacks speedup below 1.5s
		CalyxSupportRules::ApplyBeacon(Status, 10.0f, 305.0);
		TestEqual(TEXT("Refreshed beacon still yields 1.5s"), CalyxSupportRules::RescueDuration(3.0f, Status, 306.0), 1.5f, 1e-4f);

		// After expiry at t=315.1, rescue returns to exact 3.0s baseline
		TestEqual(TEXT("Expired beacon restores exact 3.0s baseline"), CalyxSupportRules::RescueDuration(3.0f, Status, 315.1), 3.0f, 1e-4f);
	}

	// 5. ResetState clears ailments, shield, beacon, circle, and beam while preserving monotonic serials
	{
		FCalSupportStatusRep Status;
		FCalyxSupportAilmentTickTimers Timers;
		FCalSupportCircleRep Circle;
		FCalSupportBeamRep Beam;

		CalyxSupportRules::ApplyAilment(Status, Timers, ECalSupportAilment::Burn, 400.0);
		CalyxSupportRules::ApplyShield(Status, 55, 6.0f, 400.0);
		CalyxSupportRules::ApplyBeacon(Status, 10.0f, 400.0);
		int32 Abs = 0;
		CalyxSupportRules::AbsorbDamage(Status, 10, 400.5, Abs);
		const uint8 SavedAbsorbSerial = Status.ShieldAbsorbSerial;

		Circle.Serial = 3;
		Circle.Center = FVector(100.0, 200.0, 0.0);
		Circle.RadiusCm = 450.0f;
		Circle.StartTime = 400.0;
		Circle.EndTime = 406.0;

		Beam.Serial = 7;
		Beam.TargetPoint = FVector(300.0, 0.0, 42.0);
		Beam.EndTime = 400.5;
		Beam.bConnected = true;

		TestTrue(TEXT("ResetStatusAndTimers mutates active status"), CalyxSupportRules::ResetStatusAndTimers(Status, Timers));
		TestFalse(TEXT("No burn after reset"), CalyxSupportRules::IsBurning(Status, 401.0));
		TestEqual(TEXT("No shield after reset"), CalyxSupportRules::ActiveShield(Status, 401.0), 0);
		TestEqual(TEXT("No beacon after reset"), CalyxSupportRules::BeaconRemaining(Status, 401.0), 0.0f, 1e-4f);
		TestEqual(TEXT("Monotonic absorb serial preserved across reset"), Status.ShieldAbsorbSerial, SavedAbsorbSerial);

		TestTrue(TEXT("ResetCircle clears active circle"), CalyxSupportRules::ResetCircle(Circle));
		TestEqual(TEXT("Circle serial preserved"), static_cast<int32>(Circle.Serial), 3);
		TestEqual(TEXT("Circle radius cleared"), Circle.RadiusCm, 0.0f, 1e-4f);

		TestTrue(TEXT("ResetBeam clears active beam"), CalyxSupportRules::ResetBeam(Beam));
		TestEqual(TEXT("Beam serial preserved"), static_cast<int32>(Beam.Serial), 7);
		TestFalse(TEXT("Beam disconnected"), Beam.bConnected);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxSupportEligibilityAndTargetScoringTest,
	"Calyx.Support.EligibilityAndTargetScoring",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxSupportEligibilityAndTargetScoringTest::RunTest(const FString&)
{
	// 1. Standing aid gates (HealBeam, Circle, Purge)
	TestTrue(TEXT("Valid ally can receive standing aid"), CalyxSupportRules::CanReceiveStandingAid(MakeValidTargetCheck(false, false), false));
	TestFalse(TEXT("Self rejected when bAllowSelf=false (HealBeam)"), CalyxSupportRules::CanReceiveStandingAid(MakeValidTargetCheck(true, false), false));
	TestTrue(TEXT("Self allowed when bAllowSelf=true (Circle/Purge)"), CalyxSupportRules::CanReceiveStandingAid(MakeValidTargetCheck(true, false), true));
	TestFalse(TEXT("Downed ally cannot receive standing heal"), CalyxSupportRules::CanReceiveStandingAid(MakeValidTargetCheck(false, true), true));

	{
		FCalyxSupportTargetCheck CrossFoundry = MakeValidTargetCheck(false, false);
		CrossFoundry.bSameFoundrySide = false;
		TestFalse(TEXT("Cross-Foundry threshold rejected"), CalyxSupportRules::CanReceiveStandingAid(CrossFoundry, true));
		TestFalse(TEXT("Cross-Foundry Beacon rejected"), CalyxSupportRules::CanReceiveBeacon(CrossFoundry));
	}
	{
		FCalyxSupportTargetCheck Unallied = MakeValidTargetCheck(false, false);
		Unallied.bAllied = false;
		TestFalse(TEXT("Non-party player rejected for healing"), CalyxSupportRules::CanReceiveStandingAid(Unallied, true));
		TestFalse(TEXT("Non-party player rejected for Beacon"), CalyxSupportRules::CanReceiveBeacon(Unallied));
	}
	{
		FCalyxSupportTargetCheck ThroughWall = MakeValidTargetCheck(false, false);
		ThroughWall.bHasLineOfSight = false;
		TestFalse(TEXT("Blocked LOS rejected for healing"), CalyxSupportRules::CanReceiveStandingAid(ThroughWall, true));
		TestFalse(TEXT("Blocked LOS rejected for Beacon"), CalyxSupportRules::CanReceiveBeacon(ThroughWall));
	}
	{
		FCalyxSupportTargetCheck Disconnected = MakeValidTargetCheck(false, false);
		Disconnected.bTargetConnected = false;
		TestFalse(TEXT("Disconnected player rejected"), CalyxSupportRules::CanReceiveStandingAid(Disconnected, true));
		TestFalse(TEXT("Disconnected player rejected for Beacon"), CalyxSupportRules::CanReceiveBeacon(Disconnected));
	}
	{
		FCalyxSupportTargetCheck Away = MakeValidTargetCheck(false, false);
		Away.bTargetAway = true;
		TestFalse(TEXT("Away player rejected"), CalyxSupportRules::CanReceiveStandingAid(Away, true));
		TestFalse(TEXT("Away player rejected for Beacon"), CalyxSupportRules::CanReceiveBeacon(Away));
	}
	{
		FCalyxSupportTargetCheck InCreation = MakeValidTargetCheck(false, false);
		InCreation.bTargetEnteredWorld = false;
		TestFalse(TEXT("Character creation player rejected"), CalyxSupportRules::CanReceiveStandingAid(InCreation, true));
		TestFalse(TEXT("Character creation player rejected for Beacon"), CalyxSupportRules::CanReceiveBeacon(InCreation));
	}

	// 2. Beacon allows downed or standing ally, never self, never dead outside Foundry
	TestTrue(TEXT("Downed Foundry ally eligible for Beacon"), CalyxSupportRules::CanReceiveBeacon(MakeValidTargetCheck(false, true)));
	TestTrue(TEXT("Standing ally eligible for Beacon shield"), CalyxSupportRules::CanReceiveBeacon(MakeValidTargetCheck(false, false)));
	TestFalse(TEXT("Self never eligible as allied Beacon target"), CalyxSupportRules::CanReceiveBeacon(MakeValidTargetCheck(true, true)));
	{
		FCalyxSupportTargetCheck DeadNonDowned = MakeValidTargetCheck(false, false);
		DeadNonDowned.bTargetAlive = false;
		DeadNonDowned.bTargetDowned = false;
		TestFalse(TEXT("Dead non-downed player rejected for Beacon"), CalyxSupportRules::CanReceiveBeacon(DeadNonDowned));
	}

	// 3. Target scoring priorities
	const float InjuredScore = CalyxSupportRules::ScoreHealBeamCandidate(true, 0.55f, 0.96f, 800.0f);
	const float FullHpScore = CalyxSupportRules::ScoreHealBeamCandidate(false, 1.0f, 1.0f, 300.0f);
	TestTrue(TEXT("HealBeam prioritizes injured ally over full-HP ally"), InjuredScore > FullHpScore);

	const float DownedBeaconScore = CalyxSupportRules::ScoreBeaconCandidate(true, false, 0.0f, 0.94f, 1400.0f);
	const float RescuingBeaconScore = CalyxSupportRules::ScoreBeaconCandidate(false, true, 0.8f, 0.98f, 600.0f);
	const float StandingBeaconScore = CalyxSupportRules::ScoreBeaconCandidate(false, false, 0.4f, 1.0f, 400.0f);
	TestTrue(TEXT("Beacon prioritizes downed ally over rescuer"), DownedBeaconScore > RescuingBeaconScore);
	TestTrue(TEXT("Beacon prioritizes active rescuer over ordinary standing ally"), RescuingBeaconScore > StandingBeaconScore);

	// 4. Late-join cosmetic cue freshness window
	TestTrue(TEXT("Fresh cue (0.10s old) plays"), CalyxSupportRules::IsCueFresh(100.0, 100.10));
	TestFalse(TEXT("Stale late-join cue (2.0s old) suppressed"), CalyxSupportRules::IsCueFresh(100.0, 102.0));
	TestFalse(TEXT("Inactive cue suppressed"), CalyxSupportRules::IsCueFresh(CalyxSupportRules::InactiveTime, 100.0));

	return true;
}

#endif
