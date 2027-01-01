#include "CalyxWeaponData.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataRulesTest,
	"Calyx.Weapons.RulesAndMetadata",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataRulesTest::RunTest(const FString& Parameters)
{
	// Global timing (seconds & ticks)
	const FCalTiming& T = CalyxWeapons::Timing();
	TestEqual(TEXT("TickSec"), T.TickSec, 0.05f, 1e-5f);
	TestEqual(TEXT("InputBufferSec"), T.InputBufferSec, 0.18f, 1e-5f);
	TestEqual(TEXT("SwapDurationSec"), T.SwapDurationSec, 0.5f, 1e-5f);
	TestEqual(TEXT("AutoHolsterSec"), T.AutoHolsterSec, 5.0f, 1e-5f);
	TestEqual(TEXT("RollIFrameTicks"), T.RollIFrameTicks, 7);
	TestEqual(TEXT("RollIFrameSec"), T.RollIFrameSec, 0.35f, 1e-5f);

	// Fighter rules
	const FCalFighter& F = CalyxWeapons::Fighter();
	TestEqual(TEXT("Fighter MaxHp"), F.MaxHp, 100);
	TestEqual(TEXT("Fighter RegenDelaySec"), F.RegenDelaySec, 4.0f, 1e-5f);
	TestEqual(TEXT("Fighter RegenPerTick"), F.RegenPerTick, 1);
	TestEqual(TEXT("Fighter RegenPerSec"), F.RegenPerSec, 20.0f, 1e-5f);
	TestEqual(TEXT("Fighter NonlethalRecoverySec"), F.NonlethalRecoverySec, 1.5f, 1e-5f);
	TestEqual(TEXT("Fighter HurtDurationSec"), F.HurtDurationSec, 0.2f, 1e-5f);

	// Training target rules
	const FCalTarget& Tg = CalyxWeapons::Target();
	TestEqual(TEXT("Target MaxHp"), Tg.MaxHp, 500);
	TestEqual(TEXT("Target RespawnSec"), Tg.RespawnSec, 4.0f, 1e-5f);
	TestEqual(TEXT("Target EngageTimeoutSec"), Tg.EngageTimeoutSec, 9.0f, 1e-5f);
	TestEqual(TEXT("Target PulseCooldownSec"), Tg.PulseCooldownSec, 2.6f, 1e-5f);
	TestEqual(TEXT("Target PulseDamage"), Tg.PulseDamage, 25);
	TestEqual(TEXT("Target ExposedMultiplier"), Tg.ExposedMultiplier, 1.5f, 1e-5f);
	TestEqual(TEXT("Target QuietHealDelaySec"), Tg.QuietHealDelaySec, 2.0f, 1e-5f);
	TestEqual(TEXT("Target DisengageHealPerTick"), Tg.DisengageHealPerTick, 3);
	TestEqual(TEXT("Target DisengageHealPerSec"), Tg.DisengageHealPerSec, 60.0f, 1e-5f);

	// Spear metadata & guard rules
	const FCalSpear& Sp = CalyxWeapons::Spear();
	TestEqualSensitive(TEXT("Spear Name"), FString(Sp.Name), FString(TEXT("Arc-Spear & Kinetic Shield")));
	TestEqualSensitive(TEXT("Spear Role"), FString(Sp.Role), FString(TEXT("Vanguard")));
	TestEqual(TEXT("Spear ComboResetSec"), Sp.ComboResetSec, 0.75f, 1e-5f);
	TestEqual(TEXT("Guard RaiseSec"), Sp.Guard.RaiseSec, 0.15f, 1e-5f);
	TestEqual(TEXT("Guard DamageMultiplier"), Sp.Guard.DamageMultiplier, 0.2f, 1e-5f);
	TestEqual(TEXT("Guard BlockChargeGain"), Sp.Guard.BlockChargeGain, 30);

	// Bow metadata & draw rules
	const FCalBow& Bw = CalyxWeapons::Bow();
	TestEqualSensitive(TEXT("Bow Name"), FString(Bw.Name), FString(TEXT("Hunter Bow")));
	TestEqualSensitive(TEXT("Bow Role"), FString(Bw.Role), FString(TEXT("Precision")));
	const FCalBowDraw& Dr = CalyxWeapons::Draw();
	TestEqual(TEXT("Draw FullDrawSec"), Dr.FullDrawSec, 0.65f, 1e-5f);
	TestEqual(TEXT("Draw MinTapDraw"), Dr.MinTapDraw, 0.1f, 1e-5f);
	TestEqual(TEXT("Draw MinDamage"), Dr.MinDamage, 20);
	TestEqual(TEXT("Draw MaxDamage"), Dr.MaxDamage, 46);
	TestEqual(TEXT("Draw MinSpeedCmPerSec"), Dr.MinSpeedCmPerSec, 3000.0f, 1e-3f);
	TestEqual(TEXT("Draw MaxSpeedCmPerSec"), Dr.MaxSpeedCmPerSec, 4200.0f, 1e-3f);
	TestEqual(TEXT("Draw WeakMultiplier"), Dr.WeakMultiplier, 1.8f, 1e-5f);
	TestEqual(TEXT("Draw ZoomWeakMultiplier"), Dr.ZoomWeakMultiplier, 2.0f, 1e-5f);
	TestEqual(TEXT("Draw LooseDurationSec"), Dr.LooseDurationSec, 0.25f, 1e-5f);
	TestEqual(TEXT("Draw LooseRecoveryStartSec"), Dr.LooseRecoveryStartSec, 0.1f, 1e-5f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataMovesTest,
	"Calyx.Weapons.MovesAndVolley",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataMovesTest::RunTest(const FString& Parameters)
{
	// Spear combo rows
	{
		const FCalMove& T1 = CalyxWeapons::Get(ECalAction::Thrust1);
		TestEqual(TEXT("Thrust1 Damage"), T1.Damage, 22);
		TestEqual(TEXT("Thrust1 ReachCm"), T1.ReachCm, 270.0f, 1e-3f);
		TestEqual(TEXT("Thrust1 HalfAngleDeg"), T1.HalfAngleDeg, FMath::RadiansToDegrees(0.58f), 1e-3f);
		TestEqual(TEXT("Thrust1 WindupSec"), T1.WindupSec, 0.1f, 1e-5f);
		TestEqual(TEXT("Thrust1 ActiveSec"), T1.ActiveSec, 0.05f, 1e-5f);
		TestEqual(TEXT("Thrust1 RecoverySec"), T1.RecoverySec, 0.2f, 1e-5f);
		TestEqual(TEXT("Thrust1 DurationSec"), T1.DurationSec, 0.35f, 1e-5f);
		TestEqual(TEXT("Thrust1 ChainSec"), T1.ChainSec, 0.3f, 1e-5f);
		TestEqual(TEXT("Thrust1 ChargeGain"), T1.ChargeGain, 8);

		const FCalMove& T2 = CalyxWeapons::Get(ECalAction::Thrust2);
		TestEqual(TEXT("Thrust2 Damage"), T2.Damage, 26);
		TestEqual(TEXT("Thrust2 ReachCm"), T2.ReachCm, 285.0f, 1e-3f);
		TestEqual(TEXT("Thrust2 HalfAngleDeg"), T2.HalfAngleDeg, FMath::RadiansToDegrees(0.62f), 1e-3f);
		TestEqual(TEXT("Thrust2 DurationSec"), T2.DurationSec, 0.35f, 1e-5f);
		TestEqual(TEXT("Thrust2 ChargeGain"), T2.ChargeGain, 10);

		const FCalMove& T3 = CalyxWeapons::Get(ECalAction::Thrust3);
		TestEqual(TEXT("Thrust3 Damage"), T3.Damage, 42);
		TestEqual(TEXT("Thrust3 ReachCm"), T3.ReachCm, 320.0f, 1e-3f);
		TestEqual(TEXT("Thrust3 HalfAngleDeg"), T3.HalfAngleDeg, FMath::RadiansToDegrees(0.72f), 1e-3f);
		TestEqual(TEXT("Thrust3 WindupSec"), T3.WindupSec, 0.15f, 1e-5f);
		TestEqual(TEXT("Thrust3 RecoverySec"), T3.RecoverySec, 0.3f, 1e-5f);
		TestEqual(TEXT("Thrust3 DurationSec"), T3.DurationSec, 0.5f, 1e-5f);
		TestEqual(TEXT("Thrust3 ChainSec"), T3.ChainSec, 0.5f, 1e-5f);
		TestEqual(TEXT("Thrust3 ChargeGain"), T3.ChargeGain, 16);
	}

	// Spear skills
	{
		const FCalMove& Lunge = CalyxWeapons::Get(ECalAction::Lunge);
		TestEqualSensitive(TEXT("Lunge Name"), FString(Lunge.Name), FString(TEXT("Shock Lunge")));
		TestEqual(TEXT("Lunge CooldownSec"), Lunge.CooldownSec, 5.5f, 1e-5f);
		TestEqual(TEXT("Lunge Damage"), Lunge.Damage, 48);
		TestEqual(TEXT("Lunge ReachCm"), Lunge.ReachCm, 340.0f, 1e-3f);
		TestEqual(TEXT("Lunge HalfAngleDeg"), Lunge.HalfAngleDeg, FMath::RadiansToDegrees(0.75f), 1e-3f);
		TestEqual(TEXT("Lunge DurationSec"), Lunge.DurationSec, 0.45f, 1e-5f);
		TestEqual(TEXT("Lunge ChargeGain"), Lunge.ChargeGain, 18);

		const FCalMove& Taunt = CalyxWeapons::Get(ECalAction::Taunt);
		TestEqualSensitive(TEXT("Taunt Name"), FString(Taunt.Name), FString(TEXT("Pulse Taunt")));
		TestEqual(TEXT("Taunt CooldownSec"), Taunt.CooldownSec, 8.0f, 1e-5f);
		TestEqual(TEXT("Taunt Damage"), Taunt.Damage, 18);
		TestEqual(TEXT("Taunt RadiusCm"), Taunt.RadiusCm, 650.0f, 1e-3f);
		TestEqual(TEXT("Taunt ShieldSec"), Taunt.ShieldSec, 2.6f, 1e-5f);
		TestEqual(TEXT("Taunt DurationSec"), Taunt.DurationSec, 0.4f, 1e-5f);
		TestEqual(TEXT("Taunt ChargeGain"), Taunt.ChargeGain, 15);

		const FCalMove& Slam = CalyxWeapons::Get(ECalAction::Slam);
		TestEqualSensitive(TEXT("Slam Name"), FString(Slam.Name), FString(TEXT("Arc Slam")));
		TestEqual(TEXT("Slam CooldownSec"), Slam.CooldownSec, 7.0f, 1e-5f);
		TestEqual(TEXT("Slam Damage"), Slam.Damage, 55);
		TestEqual(TEXT("Slam EmpoweredChargeCost"), Slam.EmpoweredChargeCost, 30);
		TestEqual(TEXT("Slam EmpoweredBonusDamage"), Slam.EmpoweredBonusDamage, 25);
		TestEqual(TEXT("Slam ReachCm"), Slam.ReachCm, 390.0f, 1e-3f);
		TestEqual(TEXT("Slam HalfAngleDeg"), Slam.HalfAngleDeg, FMath::RadiansToDegrees(1.05f), 1e-3f);
		TestEqual(TEXT("Slam ExposedSec"), Slam.ExposedSec, 5.0f, 1e-5f);
		TestEqual(TEXT("Slam StaggerDelaySec"), Slam.StaggerDelaySec, 2.2f, 1e-5f);
		TestEqual(TEXT("Slam DurationSec"), Slam.DurationSec, 0.55f, 1e-5f);
		TestEqual(TEXT("Slam ChargeGain"), Slam.ChargeGain, 12);

		const FCalMove& Dome = CalyxWeapons::Get(ECalAction::Dome);
		TestEqualSensitive(TEXT("Dome Name"), FString(Dome.Name), FString(TEXT("Aegis Dome")));
		TestEqual(TEXT("Dome CooldownSec"), Dome.CooldownSec, 12.0f, 1e-5f);
		TestEqual(TEXT("Dome RadiusCm"), Dome.RadiusCm, 450.0f, 1e-3f);
		TestEqual(TEXT("Dome DurationSec"), Dome.DurationSec, 0.45f, 1e-5f);
		TestEqual(TEXT("Dome FieldDurationSec"), Dome.FieldDurationSec, 3.5f, 1e-5f);
	}

	// Bow actions & skills
	{
		const FCalMove& Arrow = CalyxWeapons::Get(ECalAction::Arrow);
		TestEqual(TEXT("Arrow Damage"), Arrow.Damage, 46);
		TestEqual(TEXT("Arrow SpeedCmPerSec"), Arrow.SpeedCmPerSec, 4200.0f, 1e-3f);
		TestEqual(TEXT("Arrow DurationSec"), Arrow.DurationSec, 0.25f, 1e-5f);
		TestEqual(TEXT("Arrow RecoveryStartSec"), Arrow.RecoveryStartSec, 0.1f, 1e-5f);
		TestEqual(TEXT("Arrow RecoverySec"), Arrow.RecoverySec, 0.15f, 1e-5f);
		TestEqual(TEXT("Arrow ProjectileCount"), Arrow.ProjectileCount, 1);

		const FCalMove& Fire = CalyxWeapons::Get(ECalAction::Fire);
		TestEqualSensitive(TEXT("Fire Name"), FString(Fire.Name), FString(TEXT("Fire Arrow")));
		TestEqual(TEXT("Fire CooldownSec"), Fire.CooldownSec, 6.0f, 1e-5f);
		TestEqual(TEXT("Fire Damage"), Fire.Damage, 36);
		TestEqual(TEXT("Fire SpeedCmPerSec"), Fire.SpeedCmPerSec, 3800.0f, 1e-3f);
		TestEqual(TEXT("Fire BurnDamage"), Fire.BurnDamage, 12);
		TestEqual(TEXT("Fire BurnIntervalSec"), Fire.BurnIntervalSec, 0.75f, 1e-5f);
		TestEqual(TEXT("Fire BurnTicks"), Fire.BurnTicks, 4);

		const FCalMove& Frost = CalyxWeapons::Get(ECalAction::Frost);
		TestEqualSensitive(TEXT("Frost Name"), FString(Frost.Name), FString(TEXT("Frost Arrow")));
		TestEqual(TEXT("Frost CooldownSec"), Frost.CooldownSec, 7.0f, 1e-5f);
		TestEqual(TEXT("Frost Damage"), Frost.Damage, 32);
		TestEqual(TEXT("Frost SpeedCmPerSec"), Frost.SpeedCmPerSec, 3600.0f, 1e-3f);
		TestEqual(TEXT("Frost ExposedSec"), Frost.ExposedSec, 6.0f, 1e-5f);
		TestEqual(TEXT("Frost ChillDelaySec"), Frost.ChillDelaySec, 0.25f, 1e-5f);

		const FCalMove& Tear = CalyxWeapons::Get(ECalAction::Tear);
		TestEqualSensitive(TEXT("Tear Name"), FString(Tear.Name), FString(TEXT("Tearblast Shot")));
		TestEqual(TEXT("Tear CooldownSec"), Tear.CooldownSec, 8.5f, 1e-5f);
		TestEqual(TEXT("Tear Damage"), Tear.Damage, 42);
		TestEqual(TEXT("Tear BlastDamage"), Tear.BlastDamage, 34);
		TestEqual(TEXT("Tear BlastDelaySec"), Tear.BlastDelaySec, 0.35f, 1e-5f);
		TestEqual(TEXT("Tear SpeedCmPerSec"), Tear.SpeedCmPerSec, 3400.0f, 1e-3f);
		TestEqual(TEXT("Tear ExposedSec"), Tear.ExposedSec, 4.0f, 1e-5f);
		TestEqual(TEXT("Tear StaggerDelaySec"), Tear.StaggerDelaySec, 1.8f, 1e-5f);

		const FCalMove& Volley = CalyxWeapons::Get(ECalAction::Volley);
		TestEqualSensitive(TEXT("Volley Name"), FString(Volley.Name), FString(TEXT("Volley Rain")));
		TestEqual(TEXT("Volley CooldownSec"), Volley.CooldownSec, 10.0f, 1e-5f);
		TestEqual(TEXT("Volley Damage"), Volley.Damage, 24);
		TestEqual(TEXT("Volley SpeedCmPerSec"), Volley.SpeedCmPerSec, 3800.0f, 1e-3f);
		TestEqual(TEXT("Volley DurationSec"), Volley.DurationSec, 0.4f, 1e-5f);
		TestEqual(TEXT("Volley RecoveryStartSec"), Volley.RecoveryStartSec, 0.15f, 1e-5f);
		TestEqual(TEXT("Volley RecoverySec"), Volley.RecoverySec, 0.25f, 1e-5f);
		TestEqual(TEXT("Volley ProjectileCount"), Volley.ProjectileCount, 3);
	}

	// 3 Volley shots
	const TConstArrayView<FCalVolleyShot> Shots = CalyxWeapons::VolleyShots();
	TestEqual(TEXT("VolleyShots count"), Shots.Num(), 3);
	TestEqual(TEXT("Volley[0] Speed"), Shots[0].SpeedCmPerSec, 3800.0f, 1e-3f);
	TestEqual(TEXT("Volley[0] YawDeg"), Shots[0].YawOffsetDeg, 0.0f, 1e-5f);
	TestEqual(TEXT("Volley[0] PitchDeg"), Shots[0].PitchOffsetDeg, 0.0f, 1e-5f);
	TestEqual(TEXT("Volley[1] Speed"), Shots[1].SpeedCmPerSec, 3500.0f, 1e-3f);
	TestEqual(TEXT("Volley[1] YawDeg"), Shots[1].YawOffsetDeg, FMath::RadiansToDegrees(0.025f), 1e-4f);
	TestEqual(TEXT("Volley[1] PitchDeg"), Shots[1].PitchOffsetDeg, FMath::RadiansToDegrees(0.01f), 1e-4f);
	TestEqual(TEXT("Volley[2] Speed"), Shots[2].SpeedCmPerSec, 3200.0f, 1e-3f);
	TestEqual(TEXT("Volley[2] YawDeg"), Shots[2].YawOffsetDeg, FMath::RadiansToDegrees(-0.025f), 1e-4f);
	TestEqual(TEXT("Volley[2] PitchDeg"), Shots[2].PitchOffsetDeg, FMath::RadiansToDegrees(0.01f), 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataLookupAndSafetyTest,
	"Calyx.Weapons.LookupAndSafety",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataLookupAndSafetyTest::RunTest(const FString& Parameters)
{
	// Skill slot lookups (0..3)
	TestEqual(TEXT("Spear slot 0"), CalyxWeapons::Skill(false, 0), ECalAction::Lunge);
	TestEqual(TEXT("Spear slot 1"), CalyxWeapons::Skill(false, 1), ECalAction::Taunt);
	TestEqual(TEXT("Spear slot 2"), CalyxWeapons::Skill(false, 2), ECalAction::Slam);
	TestEqual(TEXT("Spear slot 3"), CalyxWeapons::Skill(false, 3), ECalAction::Dome);
	TestEqual(TEXT("Bow slot 0"), CalyxWeapons::Skill(true, 0), ECalAction::Fire);
	TestEqual(TEXT("Bow slot 1"), CalyxWeapons::Skill(true, 1), ECalAction::Frost);
	TestEqual(TEXT("Bow slot 2"), CalyxWeapons::Skill(true, 2), ECalAction::Tear);
	TestEqual(TEXT("Bow slot 3"), CalyxWeapons::Skill(true, 3), ECalAction::Volley);

	// Combo step lookups (0..2)
	TestEqual(TEXT("Combo 0"), CalyxWeapons::ComboStep(0), ECalAction::Thrust1);
	TestEqual(TEXT("Combo 1"), CalyxWeapons::ComboStep(1), ECalAction::Thrust2);
	TestEqual(TEXT("Combo 2"), CalyxWeapons::ComboStep(2), ECalAction::Thrust3);

	// IsBow classification
	TestFalse(TEXT("None is not bow"), CalyxWeapons::IsBow(ECalAction::None));
	TestFalse(TEXT("Thrust1 is not bow"), CalyxWeapons::IsBow(ECalAction::Thrust1));
	TestFalse(TEXT("Lunge is not bow"), CalyxWeapons::IsBow(ECalAction::Lunge));
	TestFalse(TEXT("Dome is not bow"), CalyxWeapons::IsBow(ECalAction::Dome));
	TestTrue(TEXT("Arrow is bow"), CalyxWeapons::IsBow(ECalAction::Arrow));
	TestTrue(TEXT("Fire is bow"), CalyxWeapons::IsBow(ECalAction::Fire));
	TestTrue(TEXT("Frost is bow"), CalyxWeapons::IsBow(ECalAction::Frost));
	TestTrue(TEXT("Tear is bow"), CalyxWeapons::IsBow(ECalAction::Tear));
	TestTrue(TEXT("Volley is bow"), CalyxWeapons::IsBow(ECalAction::Volley));

	// Draw scaling helpers
	TestEqual(TEXT("Tap draw damage (0.0)"), CalyxWeapons::EvalDrawDamage(0.0f), 20);
	TestEqual(TEXT("MinTapDraw damage (0.1)"), CalyxWeapons::EvalDrawDamage(0.1f), 20);
	TestEqual(TEXT("Half draw damage (0.55)"), CalyxWeapons::EvalDrawDamage(0.55f), 33);
	TestEqual(TEXT("Full draw damage (1.0)"), CalyxWeapons::EvalDrawDamage(1.0f), 46);
	TestEqual(TEXT("Clamped overdraw damage (2.0)"), CalyxWeapons::EvalDrawDamage(2.0f), 46);
	TestEqual(TEXT("Tap draw speed"), CalyxWeapons::EvalDrawSpeedCmPerSec(0.0f), 3000.0f, 1e-3f);
	TestEqual(TEXT("Half draw speed"), CalyxWeapons::EvalDrawSpeedCmPerSec(0.55f), 3600.0f, 1e-3f);
	TestEqual(TEXT("Full draw speed"), CalyxWeapons::EvalDrawSpeedCmPerSec(1.0f), 4200.0f, 1e-3f);

	// Invalid input safety
	const ECalAction BadAction = static_cast<ECalAction>(99);
	TestFalse(TEXT("Invalid action fails IsValid"), CalyxWeapons::IsValid(BadAction));
	TestEqual(TEXT("Get(invalid) falls back to None"), CalyxWeapons::Get(BadAction).Action, ECalAction::None);
	TestFalse(TEXT("IsBow(invalid) returns false"), CalyxWeapons::IsBow(BadAction));
	TestEqual(TEXT("Skill(-1) returns None"), CalyxWeapons::Skill(false, -1), ECalAction::None);
	TestEqual(TEXT("Skill(4) returns None"), CalyxWeapons::Skill(true, 4), ECalAction::None);
	TestEqual(TEXT("ComboStep(-1) returns None"), CalyxWeapons::ComboStep(-1), ECalAction::None);
	TestEqual(TEXT("ComboStep(3) returns None"), CalyxWeapons::ComboStep(3), ECalAction::None);
	TestEqual(TEXT("VolleyShot(-1) speed is 0"), CalyxWeapons::VolleyShot(-1).SpeedCmPerSec, 0.0f, 1e-5f);
	TestEqual(TEXT("VolleyShot(3) speed is 0"), CalyxWeapons::VolleyShot(3).SpeedCmPerSec, 0.0f, 1e-5f);

	const float NaN = std::numeric_limits<float>::quiet_NaN();
	TestEqual(TEXT("EvalDrawDamage(NaN) clamps to min"), CalyxWeapons::EvalDrawDamage(NaN), 20);
	TestEqual(TEXT("EvalDrawSpeed(NaN) clamps to min"), CalyxWeapons::EvalDrawSpeedCmPerSec(NaN), 3000.0f, 1e-3f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
