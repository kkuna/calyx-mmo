#include "CalyxWeaponData.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

// Damage and pace are compared with Config/Weapons.json itself, so changing the balance there breaks no test here.
namespace
{
const TSharedPtr<FJsonObject>& WeaponsFile()
{
	static const TSharedPtr<FJsonObject> Root = []
	{
		FString Text;
		TSharedPtr<FJsonObject> Out;
		FFileHelper::LoadFileToString(Text, *(FPaths::ProjectConfigDir() / TEXT("Weapons.json")));
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out);
		return Out;
	}();
	return Root;
}

/** The move with this action, or the block with this name, wherever it stands in the file. */
const FJsonObject* FindInFile(const TSharedPtr<FJsonValue>& In, const FString& Name)
{
	if (!In) return nullptr;
	if (In->Type == EJson::Array)
	{
		for (const TSharedPtr<FJsonValue>& Each : In->AsArray()) if (const FJsonObject* Found = FindInFile(Each, Name)) return Found;
		return nullptr;
	}
	if (In->Type != EJson::Object) return nullptr;
	FString Action;
	if (In->AsObject()->TryGetStringField(TEXT("action"), Action) && Action == Name) return In->AsObject().Get();
	for (const auto& Each : In->AsObject()->Values)
	{
		if (Each.Value->Type == EJson::Object && FString(*Each.Key) == Name) return Each.Value->AsObject().Get();
		if (const FJsonObject* Found = FindInFile(Each.Value, Name)) return Found;
	}
	return nullptr;
}

/** A missing number never matches anything. */
double NumberInFile(const TCHAR* Where, const TCHAR* Key)
{
	double Out = -1e6;
	if (!WeaponsFile()) return Out;
	const FJsonObject* Found = FindInFile(MakeShared<FJsonValueObject>(WeaponsFile()), Where);
	if (Found) Found->TryGetNumberField(Key, Out);
	return Out;
}

int32 InFile(const TCHAR* Where, const TCHAR* Key) { return FMath::RoundToInt32(NumberInFile(Where, Key)); }
float SecInFile(const TCHAR* Where, const TCHAR* Key) { return static_cast<float>(NumberInFile(Where, Key) / 1000.0); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataRulesTest,
	"Calyx.Weapons.RulesAndMetadata",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataRulesTest::RunTest(const FString& Parameters)
{
	// Global timing (seconds & ticks)
	const FCalTiming& T = CalyxWeapons::Timing();
	TestEqual(TEXT("TickSec"), T.TickSec, 0.05f, 1e-5f);
	TestEqual(TEXT("InputBufferSec"), T.InputBufferSec, static_cast<float>(WeaponsFile() ? WeaponsFile()->GetNumberField(TEXT("inputBufferMs")) / 1000.0 : -1.0), 1e-5f);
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
	TestEqual(TEXT("Draw FullDrawSec"), Dr.FullDrawSec, SecInFile(TEXT("draw"), TEXT("fullDrawMs")), 1e-5f);
	TestEqual(TEXT("Draw MinTapDraw"), Dr.MinTapDraw, (float)NumberInFile(TEXT("draw"), TEXT("minTapDraw")), 1e-5f);
	TestEqual(TEXT("Draw MinDamage"), Dr.MinDamage, InFile(TEXT("draw"), TEXT("minDamage")));
	TestEqual(TEXT("Draw MaxDamage"), Dr.MaxDamage, InFile(TEXT("draw"), TEXT("maxDamage")));
	TestEqual(TEXT("Draw MinSpeedCmPerSec"), Dr.MinSpeedCmPerSec, 3000.0f, 1e-3f);
	TestEqual(TEXT("Draw MaxSpeedCmPerSec"), Dr.MaxSpeedCmPerSec, 4200.0f, 1e-3f);
	TestEqual(TEXT("Draw WeakMultiplier"), Dr.WeakMultiplier, (float)NumberInFile(TEXT("draw"), TEXT("weakMultiplier")), 1e-5f);
	TestEqual(TEXT("Draw ZoomWeakMultiplier"), Dr.ZoomWeakMultiplier, (float)NumberInFile(TEXT("draw"), TEXT("zoomWeakMultiplier")), 1e-5f);
	TestEqual(TEXT("Draw LooseDurationSec"), Dr.LooseDurationSec, SecInFile(TEXT("draw"), TEXT("looseDurationMs")), 1e-5f);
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
		TestEqual(TEXT("Thrust1 Damage"), T1.Damage, InFile(TEXT("thrust1"), TEXT("damage")));
		TestEqual(TEXT("Thrust1 ReachCm"), T1.ReachCm, 270.0f, 1e-3f);
		TestEqual(TEXT("Thrust1 HalfAngleDeg"), T1.HalfAngleDeg, FMath::RadiansToDegrees(0.58f), 1e-3f);
		TestEqual(TEXT("Thrust1 WindupSec"), T1.WindupSec, SecInFile(TEXT("thrust1"), TEXT("windupMs")), 1e-5f);
		TestEqual(TEXT("Thrust1 ActiveSec"), T1.ActiveSec, 0.05f, 1e-5f);
		TestEqual(TEXT("Thrust1 RecoverySec"), T1.RecoverySec, SecInFile(TEXT("thrust1"), TEXT("recoveryMs")), 1e-5f);
		TestEqual(TEXT("Thrust1 DurationSec"), T1.DurationSec, T1.WindupSec + T1.ActiveSec + T1.RecoverySec, 1e-5f);
		TestEqual(TEXT("Thrust1 ChainSec"), T1.ChainSec, SecInFile(TEXT("thrust1"), TEXT("chainMs")), 1e-5f);
		TestEqual(TEXT("Thrust1 ChargeGain"), T1.ChargeGain, 8);

		const FCalMove& T2 = CalyxWeapons::Get(ECalAction::Thrust2);
		TestEqual(TEXT("Thrust2 Damage"), T2.Damage, InFile(TEXT("thrust2"), TEXT("damage")));
		TestEqual(TEXT("Thrust2 ReachCm"), T2.ReachCm, 285.0f, 1e-3f);
		TestEqual(TEXT("Thrust2 HalfAngleDeg"), T2.HalfAngleDeg, FMath::RadiansToDegrees(0.62f), 1e-3f);
		TestEqual(TEXT("Thrust2 DurationSec"), T2.DurationSec, T2.WindupSec + T2.ActiveSec + T2.RecoverySec, 1e-5f);
		TestEqual(TEXT("Thrust2 ChargeGain"), T2.ChargeGain, 10);

		const FCalMove& T3 = CalyxWeapons::Get(ECalAction::Thrust3);
		TestEqual(TEXT("Thrust3 Damage"), T3.Damage, InFile(TEXT("thrust3"), TEXT("damage")));
		TestEqual(TEXT("Thrust3 ReachCm"), T3.ReachCm, 320.0f, 1e-3f);
		TestEqual(TEXT("Thrust3 HalfAngleDeg"), T3.HalfAngleDeg, FMath::RadiansToDegrees(0.72f), 1e-3f);
		TestEqual(TEXT("Thrust3 WindupSec"), T3.WindupSec, SecInFile(TEXT("thrust3"), TEXT("windupMs")), 1e-5f);
		TestEqual(TEXT("Thrust3 RecoverySec"), T3.RecoverySec, SecInFile(TEXT("thrust3"), TEXT("recoveryMs")), 1e-5f);
		TestEqual(TEXT("Thrust3 DurationSec"), T3.DurationSec, T3.WindupSec + T3.ActiveSec + T3.RecoverySec, 1e-5f);
		TestEqual(TEXT("Thrust3 ChainSec"), T3.ChainSec, SecInFile(TEXT("thrust3"), TEXT("chainMs")), 1e-5f);
		TestEqual(TEXT("Thrust3 ChargeGain"), T3.ChargeGain, 16);
	}

	// Spear skills
	{
		const FCalMove& Lunge = CalyxWeapons::Get(ECalAction::Lunge);
		TestEqualSensitive(TEXT("Lunge Name"), FString(Lunge.Name), FString(TEXT("Shock Lunge")));
		TestEqual(TEXT("Lunge CooldownSec"), Lunge.CooldownSec, 5.5f, 1e-5f);
		TestEqual(TEXT("Lunge Damage"), Lunge.Damage, InFile(TEXT("lunge"), TEXT("damage")));
		TestEqual(TEXT("Lunge ReachCm"), Lunge.ReachCm, 340.0f, 1e-3f);
		TestEqual(TEXT("Lunge HalfAngleDeg"), Lunge.HalfAngleDeg, FMath::RadiansToDegrees(0.75f), 1e-3f);
		TestEqual(TEXT("Lunge DurationSec"), Lunge.DurationSec, 0.45f, 1e-5f);
		TestEqual(TEXT("Lunge ChargeGain"), Lunge.ChargeGain, 18);

		const FCalMove& Taunt = CalyxWeapons::Get(ECalAction::Taunt);
		TestEqualSensitive(TEXT("Taunt Name"), FString(Taunt.Name), FString(TEXT("Pulse Taunt")));
		TestEqual(TEXT("Taunt CooldownSec"), Taunt.CooldownSec, 8.0f, 1e-5f);
		TestEqual(TEXT("Taunt Damage"), Taunt.Damage, InFile(TEXT("taunt"), TEXT("damage")));
		TestEqual(TEXT("Taunt RadiusCm"), Taunt.RadiusCm, 650.0f, 1e-3f);
		TestEqual(TEXT("Taunt ShieldSec"), Taunt.ShieldSec, 2.6f, 1e-5f);
		TestEqual(TEXT("Taunt DurationSec"), Taunt.DurationSec, 0.4f, 1e-5f);
		TestEqual(TEXT("Taunt ChargeGain"), Taunt.ChargeGain, 15);

		const FCalMove& Slam = CalyxWeapons::Get(ECalAction::Slam);
		TestEqualSensitive(TEXT("Slam Name"), FString(Slam.Name), FString(TEXT("Arc Slam")));
		TestEqual(TEXT("Slam CooldownSec"), Slam.CooldownSec, 7.0f, 1e-5f);
		TestEqual(TEXT("Slam Damage"), Slam.Damage, InFile(TEXT("slam"), TEXT("damage")));
		TestEqual(TEXT("Slam EmpoweredChargeCost"), Slam.EmpoweredChargeCost, 30);
		TestEqual(TEXT("Slam EmpoweredBonusDamage"), Slam.EmpoweredBonusDamage, InFile(TEXT("slam"), TEXT("empoweredBonusDamage")));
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
		TestEqual(TEXT("Arrow Damage"), Arrow.Damage, InFile(TEXT("draw"), TEXT("maxDamage")));
		TestEqual(TEXT("Arrow SpeedCmPerSec"), Arrow.SpeedCmPerSec, 4200.0f, 1e-3f);
		TestEqual(TEXT("Arrow DurationSec"), Arrow.DurationSec, SecInFile(TEXT("draw"), TEXT("looseDurationMs")), 1e-5f);
		TestEqual(TEXT("Arrow RecoveryStartSec"), Arrow.RecoveryStartSec, 0.1f, 1e-5f);
		TestEqual(TEXT("Arrow RecoverySec"), Arrow.RecoverySec, 0.25f, 1e-5f);
		TestEqual(TEXT("Arrow ProjectileCount"), Arrow.ProjectileCount, 1);

		const FCalMove& Fire = CalyxWeapons::Get(ECalAction::Fire);
		TestEqualSensitive(TEXT("Fire Name"), FString(Fire.Name), FString(TEXT("Fire Arrow")));
		TestEqual(TEXT("Fire CooldownSec"), Fire.CooldownSec, 6.0f, 1e-5f);
		TestEqual(TEXT("Fire Damage"), Fire.Damage, InFile(TEXT("fire"), TEXT("damage")));
		TestEqual(TEXT("Fire SpeedCmPerSec"), Fire.SpeedCmPerSec, 3800.0f, 1e-3f);
		TestEqual(TEXT("Fire BurnDamage"), Fire.BurnDamage, InFile(TEXT("fire"), TEXT("burnDamage")));
		TestEqual(TEXT("Fire BurnIntervalSec"), Fire.BurnIntervalSec, 0.75f, 1e-5f);
		TestEqual(TEXT("Fire BurnTicks"), Fire.BurnTicks, 4);

		const FCalMove& Frost = CalyxWeapons::Get(ECalAction::Frost);
		TestEqualSensitive(TEXT("Frost Name"), FString(Frost.Name), FString(TEXT("Frost Arrow")));
		TestEqual(TEXT("Frost CooldownSec"), Frost.CooldownSec, 7.0f, 1e-5f);
		TestEqual(TEXT("Frost Damage"), Frost.Damage, InFile(TEXT("frost"), TEXT("damage")));
		TestEqual(TEXT("Frost SpeedCmPerSec"), Frost.SpeedCmPerSec, 3600.0f, 1e-3f);
		TestEqual(TEXT("Frost ExposedSec"), Frost.ExposedSec, 6.0f, 1e-5f);
		TestEqual(TEXT("Frost ChillDelaySec"), Frost.ChillDelaySec, 0.25f, 1e-5f);

		const FCalMove& Tear = CalyxWeapons::Get(ECalAction::Tear);
		TestEqualSensitive(TEXT("Tear Name"), FString(Tear.Name), FString(TEXT("Tearblast Shot")));
		TestEqual(TEXT("Tear CooldownSec"), Tear.CooldownSec, 8.5f, 1e-5f);
		TestEqual(TEXT("Tear Damage"), Tear.Damage, InFile(TEXT("tear"), TEXT("damage")));
		TestEqual(TEXT("Tear BlastDamage"), Tear.BlastDamage, InFile(TEXT("tear"), TEXT("blastDamage")));
		TestEqual(TEXT("Tear BlastDelaySec"), Tear.BlastDelaySec, 0.35f, 1e-5f);
		TestEqual(TEXT("Tear SpeedCmPerSec"), Tear.SpeedCmPerSec, 3400.0f, 1e-3f);
		TestEqual(TEXT("Tear ExposedSec"), Tear.ExposedSec, 4.0f, 1e-5f);
		TestEqual(TEXT("Tear StaggerDelaySec"), Tear.StaggerDelaySec, 1.8f, 1e-5f);

		const FCalMove& Volley = CalyxWeapons::Get(ECalAction::Volley);
		TestEqualSensitive(TEXT("Volley Name"), FString(Volley.Name), FString(TEXT("Volley Rain")));
		TestEqual(TEXT("Volley CooldownSec"), Volley.CooldownSec, 10.0f, 1e-5f);
		TestEqual(TEXT("Volley Damage"), Volley.Damage, InFile(TEXT("volley"), TEXT("damage")));
		TestEqual(TEXT("Volley SpeedCmPerSec"), Volley.SpeedCmPerSec, 3800.0f, 1e-3f);
		TestEqual(TEXT("Volley DurationSec"), Volley.DurationSec, SecInFile(TEXT("volley"), TEXT("drawMs")) + SecInFile(TEXT("volley"), TEXT("durationMs")), 1e-5f);
		TestEqual(TEXT("Volley RecoveryStartSec"), Volley.RecoveryStartSec, SecInFile(TEXT("volley"), TEXT("drawMs")) + SecInFile(TEXT("volley"), TEXT("recoveryStartMs")), 1e-5f);
		TestEqual(TEXT("Volley RecoverySec"), Volley.RecoverySec, SecInFile(TEXT("volley"), TEXT("durationMs")) - SecInFile(TEXT("volley"), TEXT("recoveryStartMs")), 1e-5f);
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
	TestEqual(TEXT("Tap draw damage (0.0)"), CalyxWeapons::EvalDrawDamage(0.0f), InFile(TEXT("draw"), TEXT("minDamage")));
	TestEqual(TEXT("MinTapDraw damage (0.4)"), CalyxWeapons::EvalDrawDamage(0.4f), InFile(TEXT("draw"), TEXT("minDamage")));
	TestEqual(TEXT("Half draw damage (0.7)"), static_cast<float>(CalyxWeapons::EvalDrawDamage(0.7f)), (InFile(TEXT("draw"), TEXT("minDamage")) + InFile(TEXT("draw"), TEXT("maxDamage"))) * 0.5f, 0.51f);
	TestEqual(TEXT("Full draw damage (1.0)"), CalyxWeapons::EvalDrawDamage(1.0f), InFile(TEXT("draw"), TEXT("maxDamage")));
	TestEqual(TEXT("Clamped overdraw damage (2.0)"), CalyxWeapons::EvalDrawDamage(2.0f), InFile(TEXT("draw"), TEXT("maxDamage")));
	TestEqual(TEXT("Tap draw speed"), CalyxWeapons::EvalDrawSpeedCmPerSec(0.0f), 3000.0f, 1e-3f);
	TestEqual(TEXT("Half draw speed"), CalyxWeapons::EvalDrawSpeedCmPerSec(0.7f), 3600.0f, 1e-3f);
	TestEqual(TEXT("Full draw speed"), CalyxWeapons::EvalDrawSpeedCmPerSec(1.0f), 4200.0f, 1e-3f);

	// Invalid input safety
	const ECalAction BadAction = static_cast<ECalAction>(99);
	const ECalyxWeapon BadWeapon = static_cast<ECalyxWeapon>(99);
	TestFalse(TEXT("Invalid action fails IsValid"), CalyxWeapons::IsValid(BadAction));
	TestEqual(TEXT("Get(invalid) falls back to None"), CalyxWeapons::Get(BadAction).Action, ECalAction::None);
	TestFalse(TEXT("IsBow(invalid) returns false"), CalyxWeapons::IsBow(BadAction));
	TestEqual(TEXT("WeaponFor(invalid) falls back to Spear"), CalyxWeapons::WeaponFor(BadAction), ECalyxWeapon::Spear);
	TestEqual(TEXT("Skill(-1) returns None"), CalyxWeapons::Skill(false, -1), ECalAction::None);
	TestEqual(TEXT("Skill(4) returns None"), CalyxWeapons::Skill(true, 4), ECalAction::None);
	TestEqual(TEXT("Skill(BadWeapon, 0) returns None"), CalyxWeapons::Skill(BadWeapon, 0), ECalAction::None);
	TestEqual(TEXT("Skill(Maul, 4) returns None"), CalyxWeapons::Skill(ECalyxWeapon::Maul, 4), ECalAction::None);
	TestEqual(TEXT("Primary(BadWeapon) returns None"), CalyxWeapons::Primary(BadWeapon), ECalAction::None);
	TestEqual(TEXT("Secondary(BadWeapon) returns None"), CalyxWeapons::Secondary(BadWeapon), ECalAction::None);
	TestEqual(TEXT("WeaponInfo(BadWeapon) primary is None"), CalyxWeapons::WeaponInfo(BadWeapon).PrimaryAction, ECalAction::None);
	TestEqual(TEXT("ComboStep(-1) returns None"), CalyxWeapons::ComboStep(-1), ECalAction::None);
	TestEqual(TEXT("ComboStep(3) returns None"), CalyxWeapons::ComboStep(3), ECalAction::None);
	TestEqual(TEXT("VolleyShot(-1) speed is 0"), CalyxWeapons::VolleyShot(-1).SpeedCmPerSec, 0.0f, 1e-5f);
	TestEqual(TEXT("VolleyShot(3) speed is 0"), CalyxWeapons::VolleyShot(3).SpeedCmPerSec, 0.0f, 1e-5f);

	const float NaN = std::numeric_limits<float>::quiet_NaN();
	TestEqual(TEXT("EvalDrawDamage(NaN) clamps to min"), CalyxWeapons::EvalDrawDamage(NaN), InFile(TEXT("draw"), TEXT("minDamage")));
	TestEqual(TEXT("EvalDrawSpeed(NaN) clamps to min"), CalyxWeapons::EvalDrawSpeedCmPerSec(NaN), 3000.0f, 1e-3f);
	TestEqual(TEXT("EvalMaulSmashDamage(NaN) clamps to min"), CalyxWeapons::EvalMaulSmashDamage(NaN), InFile(TEXT("maulSmash"), TEXT("minDamage")));
	TestEqual(TEXT("EvalPulseLobDamage(NaN) clamps to min"), CalyxWeapons::EvalPulseLobDamage(NaN), InFile(TEXT("pulseLob"), TEXT("minDamage")));
	TestEqual(TEXT("EvalPulseLobSpeed(NaN) clamps to min"), CalyxWeapons::EvalPulseLobSpeedCmPerSec(NaN), 1800.0f, 1e-3f);
	TestEqual(TEXT("EvalPulseLobRadius(NaN) clamps to min"), CalyxWeapons::EvalPulseLobRadiusCm(NaN), 250.0f, 1e-3f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataNewRolesMetadataTest,
	"Calyx.Weapons.NewRolesMetadata",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataNewRolesMetadataTest::RunTest(const FString& Parameters)
{
	// Shock-Maul metadata & tuning
	const FCalMaul& Maul = CalyxWeapons::Maul();
	TestEqualSensitive(TEXT("Maul Name"), FString(Maul.Name), FString(TEXT("Shock-Maul")));
	TestEqualSensitive(TEXT("Maul Role"), FString(Maul.Role), FString(TEXT("Bruiser")));
	TestEqual(TEXT("Maul FullChargeSec"), Maul.Charge.FullChargeSec, SecInFile(TEXT("maulSmash"), TEXT("fullChargeMs")), 1e-5f);
	TestEqual(TEXT("Maul MinTapCharge"), Maul.Charge.MinTapCharge, 0.15f, 1e-5f);
	TestEqual(TEXT("Maul MinDamage"), Maul.Charge.MinDamage, InFile(TEXT("maulSmash"), TEXT("minDamage")));
	TestEqual(TEXT("Maul MaxDamage"), Maul.Charge.MaxDamage, InFile(TEXT("maulSmash"), TEXT("maxDamage")));
	TestEqual(TEXT("Maul Whirlwind TickDamage"), Maul.Whirlwind.TickDamage, InFile(TEXT("whirlwind"), TEXT("tickDamage")));
	TestEqual(TEXT("Maul Whirlwind TickIntervalSec"), Maul.Whirlwind.TickIntervalSec, 0.25f, 1e-5f);
	TestEqual(TEXT("Maul Whirlwind TickCount"), Maul.Whirlwind.TickCount, 4);
	TestEqual(TEXT("Maul Whirlwind MoveSpeedMultiplier"), Maul.Whirlwind.MoveSpeedMultiplier, 0.75f, 1e-5f);
	TestEqual(TEXT("Maul Leap SpeedCmPerSec"), Maul.Leap.SpeedCmPerSec, 1400.0f, 1e-3f);
	TestEqual(TEXT("Maul Leap MaxDistanceCm"), Maul.Leap.MaxDistanceCm, 750.0f, 1e-3f);
	TestEqual(TEXT("Maul Leap ImpactRadiusCm"), Maul.Leap.ImpactRadiusCm, 360.0f, 1e-3f);
	TestEqual(TEXT("Maul Leap PartTearMultiplier"), Maul.Leap.PartTearMultiplier, 1.75f, 1e-5f);
	TestEqual(TEXT("Maul Overdrive DurationSec"), Maul.Overdrive.DurationSec, 6.0f, 1e-5f);
	TestEqual(TEXT("Maul Overdrive AttackSpeedMultiplier"), Maul.Overdrive.AttackSpeedMultiplier, 1.35f, 1e-5f);
	TestEqual(TEXT("Maul Overdrive BonusShockDamage"), Maul.Overdrive.BonusShockDamage, InFile(TEXT("overdrive"), TEXT("bonusShockDamage")));
	TestEqual(TEXT("Maul Overdrive ShockBuildupPerHit"), Maul.Overdrive.ShockBuildupPerHit, 25.0f, 1e-5f);

	// Pulse Staff metadata & tuning
	const FCalPulse& Pulse = CalyxWeapons::Pulse();
	TestEqualSensitive(TEXT("Pulse Name"), FString(Pulse.Name), FString(TEXT("Pulse Staff")));
	TestEqualSensitive(TEXT("Pulse Role"), FString(Pulse.Role), FString(TEXT("Control")));
	TestEqual(TEXT("Pulse FullChargeSec"), Pulse.Charge.FullChargeSec, SecInFile(TEXT("pulseLob"), TEXT("fullChargeMs")), 1e-5f);
	TestEqual(TEXT("Pulse MinTapCharge"), Pulse.Charge.MinTapCharge, 0.15f, 1e-5f);
	TestEqual(TEXT("Pulse MinDamage"), Pulse.Charge.MinDamage, InFile(TEXT("pulseLob"), TEXT("minDamage")));
	TestEqual(TEXT("Pulse MaxDamage"), Pulse.Charge.MaxDamage, InFile(TEXT("pulseLob"), TEXT("maxDamage")));
	TestEqual(TEXT("Pulse MinSpeedCmPerSec"), Pulse.Charge.MinSpeedCmPerSec, 1800.0f, 1e-3f);
	TestEqual(TEXT("Pulse MaxSpeedCmPerSec"), Pulse.Charge.MaxSpeedCmPerSec, 2800.0f, 1e-3f);
	TestEqual(TEXT("Pulse MinRadiusCm"), Pulse.Charge.MinRadiusCm, 250.0f, 1e-3f);
	TestEqual(TEXT("Pulse MaxRadiusCm"), Pulse.Charge.MaxRadiusCm, 400.0f, 1e-3f);
	TestEqual(TEXT("Pulse Blaze PoolTickDamage"), Pulse.Blaze.PoolTickDamage, InFile(TEXT("blaze"), TEXT("burnDamage")));
	TestEqual(TEXT("Pulse Blaze PoolTickIntervalSec"), Pulse.Blaze.PoolTickIntervalSec, 0.8f, 1e-5f);
	TestEqual(TEXT("Pulse Blaze PoolTicks"), Pulse.Blaze.PoolTicks, 5);
	TestEqual(TEXT("Pulse Blaze FireBuildupPerTick"), Pulse.Blaze.FireBuildupPerTick, 20.0f, 1e-5f);
	TestEqual(TEXT("Pulse Tether RootSec"), Pulse.Tether.RootSec, 2.0f, 1e-5f);
	TestEqual(TEXT("Pulse Tether SlowSec"), Pulse.Tether.SlowSec, 3.5f, 1e-5f);
	TestEqual(TEXT("Pulse Tether SlowMultiplier"), Pulse.Tether.SlowMultiplier, 0.45f, 1e-5f);
	TestEqual(TEXT("Pulse Tether ShockBuildup"), Pulse.Tether.ShockBuildup, 55.0f, 1e-5f);
	TestEqual(TEXT("Pulse Nova FrostBuildup"), Pulse.Nova.FrostBuildup, 65.0f, 1e-5f);
	TestEqual(TEXT("Pulse Beam TickDamage"), Pulse.Beam.TickDamage, InFile(TEXT("beam"), TEXT("tickDamage")));
	TestEqual(TEXT("Pulse Beam TickIntervalSec"), Pulse.Beam.TickIntervalSec, 0.2f, 1e-5f);
	TestEqual(TEXT("Pulse Beam TickCount"), Pulse.Beam.TickCount, 8);
	TestEqual(TEXT("Pulse Beam RangeCm"), Pulse.Beam.RangeCm, 2200.0f, 1e-3f);
	TestEqual(TEXT("Pulse Beam WidthCm"), Pulse.Beam.WidthCm, 85.0f, 1e-3f);
	TestEqual(TEXT("Pulse Beam ShockBuildupPerTick"), Pulse.Beam.ShockBuildupPerTick, 10.0f, 1e-5f);

	// Mender's Staff metadata & tuning
	const FCalMender& Mender = CalyxWeapons::Mender();
	TestEqualSensitive(TEXT("Mender Name"), FString(Mender.Name), FString(TEXT("Mender's Staff")));
	TestEqualSensitive(TEXT("Mender Role"), FString(Mender.Role), FString(TEXT("Support")));
	TestEqual(TEXT("Mender HealBeam HealPerTick"), Mender.HealBeam.HealPerTick, 8);
	TestEqual(TEXT("Mender HealBeam TickIntervalSec"), Mender.HealBeam.TickIntervalSec, 0.25f, 1e-5f);
	TestEqual(TEXT("Mender HealBeam RangeCm"), Mender.HealBeam.RangeCm, 1800.0f, 1e-3f);
	TestEqual(TEXT("Mender HealBeam HalfAngleDeg"), Mender.HealBeam.HalfAngleDeg, FMath::RadiansToDegrees(0.45f), 1e-3f);
	TestEqual(TEXT("Mender HealBeam ThreatPerHeal"), Mender.HealBeam.ThreatPerHeal, 0.35f, 1e-5f);
	TestEqual(TEXT("Mender Circle HealPerTick"), Mender.Circle.HealPerTick, 10);
	TestEqual(TEXT("Mender Circle TickIntervalSec"), Mender.Circle.TickIntervalSec, 1.0f, 1e-5f);
	TestEqual(TEXT("Mender Circle TickCount"), Mender.Circle.TickCount, 6);
	TestEqual(TEXT("Mender Circle RangeCm"), Mender.Circle.RangeCm, 1400.0f, 1e-3f);
	TestEqual(TEXT("Mender Circle RadiusCm"), Mender.Circle.RadiusCm, 500.0f, 1e-3f);
	TestEqual(TEXT("Mender Circle DurationSec"), Mender.Circle.DurationSec, 6.0f, 1e-5f);
	TestEqual(TEXT("Mender Circle ThreatPerHeal"), Mender.Circle.ThreatPerHeal, 0.35f, 1e-5f);
	TestEqual(TEXT("Mender Purge BurstHeal"), Mender.Purge.BurstHeal, 28);
	TestEqual(TEXT("Mender Purge RadiusCm"), Mender.Purge.RadiusCm, 650.0f, 1e-3f);
	TestEqual(TEXT("Mender Purge ThreatPerHeal"), Mender.Purge.ThreatPerHeal, 0.35f, 1e-5f);
	TestEqual(TEXT("Mender Mark RangeCm"), Mender.Mark.RangeCm, 2800.0f, 1e-3f);
	TestEqual(TEXT("Mender Mark DurationSec"), Mender.Mark.DurationSec, 8.0f, 1e-5f);
	TestEqual(TEXT("Mender Mark PartyDamageMultiplier"), Mender.Mark.PartyDamageMultiplier, 1.2f, 1e-5f);
	TestEqual(TEXT("Mender Beacon RangeCm"), Mender.Beacon.RangeCm, 2000.0f, 1e-3f);
	TestEqual(TEXT("Mender Beacon RadiusCm"), Mender.Beacon.RadiusCm, 400.0f, 1e-3f);
	TestEqual(TEXT("Mender Beacon ShieldSec"), Mender.Beacon.ShieldSec, 3.5f, 1e-5f);
	TestEqual(TEXT("Mender Beacon DurationSec"), Mender.Beacon.DurationSec, 6.0f, 1e-5f);
	TestEqual(TEXT("Mender Beacon ReviveSpeedMultiplier"), Mender.Beacon.ReviveSpeedMultiplier, 2.0f, 1e-5f);
	TestEqual(TEXT("Mender Beacon ReviveHealBonus"), Mender.Beacon.ReviveHealBonus, 15);

	// Common WeaponInfo lookup across all 5 roster weapons
	TestEqual(TEXT("WeaponInfo Spear Primary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Spear).PrimaryAction, ECalAction::Thrust1);
	TestEqual(TEXT("WeaponInfo Spear Secondary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Spear).SecondaryAction, ECalAction::None);
	TestEqual(TEXT("WeaponInfo Bow Primary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Bow).PrimaryAction, ECalAction::Arrow);
	TestEqual(TEXT("WeaponInfo Bow Secondary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Bow).SecondaryAction, ECalAction::None);
	TestEqual(TEXT("WeaponInfo Maul Primary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Maul).PrimaryAction, ECalAction::MaulSwing);
	TestEqual(TEXT("WeaponInfo Maul Secondary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Maul).SecondaryAction, ECalAction::MaulSmash);
	TestEqual(TEXT("WeaponInfo Pulse Primary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Pulse).PrimaryAction, ECalAction::PulseBolt);
	TestEqual(TEXT("WeaponInfo Pulse Secondary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Pulse).SecondaryAction, ECalAction::PulseLob);
	TestEqual(TEXT("WeaponInfo Mender Primary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Mender).PrimaryAction, ECalAction::MenderBolt);
	TestEqual(TEXT("WeaponInfo Mender Secondary"), CalyxWeapons::WeaponInfo(ECalyxWeapon::Mender).SecondaryAction, ECalAction::HealBeam);

	// Charge scaling helpers for MaulSmash and PulseLob
	TestEqual(TEXT("MaulSmash tap (0.0)"), CalyxWeapons::EvalMaulSmashDamage(0.0f), InFile(TEXT("maulSmash"), TEXT("minDamage")));
	TestEqual(TEXT("MaulSmash minTap (0.15)"), CalyxWeapons::EvalMaulSmashDamage(0.15f), InFile(TEXT("maulSmash"), TEXT("minDamage")));
	TestEqual(TEXT("MaulSmash mid (0.575)"), static_cast<float>(CalyxWeapons::EvalMaulSmashDamage(0.575f)), (InFile(TEXT("maulSmash"), TEXT("minDamage")) + InFile(TEXT("maulSmash"), TEXT("maxDamage"))) * 0.5f, 0.51f);
	TestEqual(TEXT("MaulSmash full (1.0)"), CalyxWeapons::EvalMaulSmashDamage(1.0f), InFile(TEXT("maulSmash"), TEXT("maxDamage")));
	TestEqual(TEXT("MaulSmash clamp (2.0)"), CalyxWeapons::EvalMaulSmashDamage(2.0f), InFile(TEXT("maulSmash"), TEXT("maxDamage")));

	TestEqual(TEXT("PulseLob tap dmg (0.0)"), CalyxWeapons::EvalPulseLobDamage(0.0f), InFile(TEXT("pulseLob"), TEXT("minDamage")));
	TestEqual(TEXT("PulseLob mid dmg (0.575)"), static_cast<float>(CalyxWeapons::EvalPulseLobDamage(0.575f)), (InFile(TEXT("pulseLob"), TEXT("minDamage")) + InFile(TEXT("pulseLob"), TEXT("maxDamage"))) * 0.5f, 0.51f);
	TestEqual(TEXT("PulseLob full dmg (1.0)"), CalyxWeapons::EvalPulseLobDamage(1.0f), InFile(TEXT("pulseLob"), TEXT("maxDamage")));
	TestEqual(TEXT("PulseLob tap speed (0.0)"), CalyxWeapons::EvalPulseLobSpeedCmPerSec(0.0f), 1800.0f, 1e-3f);
	TestEqual(TEXT("PulseLob mid speed (0.575)"), CalyxWeapons::EvalPulseLobSpeedCmPerSec(0.575f), 2300.0f, 1e-3f);
	TestEqual(TEXT("PulseLob full speed (1.0)"), CalyxWeapons::EvalPulseLobSpeedCmPerSec(1.0f), 2800.0f, 1e-3f);
	TestEqual(TEXT("PulseLob tap radius (0.0)"), CalyxWeapons::EvalPulseLobRadiusCm(0.0f), 250.0f, 1e-3f);
	TestEqual(TEXT("PulseLob mid radius (0.575)"), CalyxWeapons::EvalPulseLobRadiusCm(0.575f), 325.0f, 1e-3f);
	TestEqual(TEXT("PulseLob full radius (1.0)"), CalyxWeapons::EvalPulseLobRadiusCm(1.0f), 400.0f, 1e-3f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataNewMovesAndOrderTest,
	"Calyx.Weapons.NewMovesAndOrder",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataNewMovesAndOrderTest::RunTest(const FString& Parameters)
{
	// Exact array lengths and enum ordering 0..30
	TestEqual(TEXT("ActionCount"), CalyxWeapons::ActionCount, 31);
	TestEqual(TEXT("WeaponCount"), CalyxRoster::WeaponCount, 5);
	TestEqual(TEXT("SkillSlotCount"), CalyxWeapons::SkillSlotCount, 4);

	const ECalAction ExpectedOrder[CalyxWeapons::ActionCount] = {
		ECalAction::None,
		ECalAction::Thrust1,
		ECalAction::Thrust2,
		ECalAction::Thrust3,
		ECalAction::Lunge,
		ECalAction::Taunt,
		ECalAction::Slam,
		ECalAction::Dome,
		ECalAction::Arrow,
		ECalAction::Fire,
		ECalAction::Frost,
		ECalAction::Tear,
		ECalAction::Volley,
		ECalAction::MaulSwing,
		ECalAction::MaulSmash,
		ECalAction::Cleave,
		ECalAction::Whirlwind,
		ECalAction::Leap,
		ECalAction::Overdrive,
		ECalAction::PulseBolt,
		ECalAction::PulseLob,
		ECalAction::Blaze,
		ECalAction::Tether,
		ECalAction::Nova,
		ECalAction::Beam,
		ECalAction::MenderBolt,
		ECalAction::HealBeam,
		ECalAction::Circle,
		ECalAction::Purge,
		ECalAction::Mark,
		ECalAction::Beacon,
	};

	const ECalyxWeapon ExpectedWeapons[CalyxWeapons::ActionCount] = {
		ECalyxWeapon::Spear,
		ECalyxWeapon::Spear, ECalyxWeapon::Spear, ECalyxWeapon::Spear,
		ECalyxWeapon::Spear, ECalyxWeapon::Spear, ECalyxWeapon::Spear, ECalyxWeapon::Spear,
		ECalyxWeapon::Bow, ECalyxWeapon::Bow, ECalyxWeapon::Bow, ECalyxWeapon::Bow, ECalyxWeapon::Bow,
		ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Maul, ECalyxWeapon::Maul,
		ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse, ECalyxWeapon::Pulse,
		ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Mender, ECalyxWeapon::Mender,
	};

	for (int32 Index = 0; Index < CalyxWeapons::ActionCount; ++Index)
	{
		const ECalAction Act = ExpectedOrder[Index];
		TestEqual(FString::Printf(TEXT("Enum numeric index %d"), Index), static_cast<int32>(Act), Index);
		TestTrue(FString::Printf(TEXT("Action %d is valid"), Index), CalyxWeapons::IsValid(Act));
		const FCalMove& Move = CalyxWeapons::Get(Act);
		TestEqual(FString::Printf(TEXT("Move[%d].Action"), Index), Move.Action, Act);
		TestEqual(FString::Printf(TEXT("WeaponFor(%d)"), Index), CalyxWeapons::WeaponFor(Act), ExpectedWeapons[Index]);
		const bool bExpectedBow = (ExpectedWeapons[Index] == ECalyxWeapon::Bow);
		TestEqual(FString::Printf(TEXT("IsBow(%d) exact"), Index), CalyxWeapons::IsBow(Act), bExpectedBow);
		TestEqual(FString::Printf(TEXT("Move[%d].bBow exact"), Index), Move.bBow, bExpectedBow);
	}
	TestFalse(TEXT("ActionCount is out of range"), CalyxWeapons::IsValid(static_cast<ECalAction>(CalyxWeapons::ActionCount)));

	// Primary / Secondary contract helpers
	TestEqual(TEXT("Primary Spear"), CalyxWeapons::Primary(ECalyxWeapon::Spear), ECalAction::Thrust1);
	TestEqual(TEXT("Primary Bow"), CalyxWeapons::Primary(ECalyxWeapon::Bow), ECalAction::Arrow);
	TestEqual(TEXT("Primary Maul"), CalyxWeapons::Primary(ECalyxWeapon::Maul), ECalAction::MaulSwing);
	TestEqual(TEXT("Primary Pulse"), CalyxWeapons::Primary(ECalyxWeapon::Pulse), ECalAction::PulseBolt);
	TestEqual(TEXT("Primary Mender"), CalyxWeapons::Primary(ECalyxWeapon::Mender), ECalAction::MenderBolt);

	TestEqual(TEXT("Secondary Spear"), CalyxWeapons::Secondary(ECalyxWeapon::Spear), ECalAction::None);
	TestEqual(TEXT("Secondary Bow"), CalyxWeapons::Secondary(ECalyxWeapon::Bow), ECalAction::None);
	TestEqual(TEXT("Secondary Maul"), CalyxWeapons::Secondary(ECalyxWeapon::Maul), ECalAction::MaulSmash);
	TestEqual(TEXT("Secondary Pulse"), CalyxWeapons::Secondary(ECalyxWeapon::Pulse), ECalAction::PulseLob);
	TestEqual(TEXT("Secondary Mender"), CalyxWeapons::Secondary(ECalyxWeapon::Mender), ECalAction::HealBeam);

	// Exact skill slot mapping for all 5 weapons x 4 slots
	const ECalAction ExpectedSkills[CalyxRoster::WeaponCount][CalyxWeapons::SkillSlotCount] = {
		{ ECalAction::Lunge, ECalAction::Taunt, ECalAction::Slam, ECalAction::Dome },
		{ ECalAction::Fire, ECalAction::Frost, ECalAction::Tear, ECalAction::Volley },
		{ ECalAction::Cleave, ECalAction::Whirlwind, ECalAction::Leap, ECalAction::Overdrive },
		{ ECalAction::Blaze, ECalAction::Tether, ECalAction::Nova, ECalAction::Beam },
		{ ECalAction::Circle, ECalAction::Purge, ECalAction::Mark, ECalAction::Beacon },
	};

	for (int32 W = 0; W < CalyxRoster::WeaponCount; ++W)
	{
		const ECalyxWeapon Weapon = static_cast<ECalyxWeapon>(W);
		for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
		{
			const ECalAction Act = CalyxWeapons::Skill(Weapon, Slot);
			TestEqual(FString::Printf(TEXT("Skill(%d,%d)"), W, Slot), Act, ExpectedSkills[W][Slot]);
			TestEqual(FString::Printf(TEXT("Move SkillSlot (%d,%d)"), W, Slot), CalyxWeapons::Get(Act).SkillSlot, Slot);
			TestEqual(FString::Printf(TEXT("Skill WeaponFor (%d,%d)"), W, Slot), CalyxWeapons::WeaponFor(Act), Weapon);
			TestTrue(FString::Printf(TEXT("Skill CooldownSec > 0 (%d,%d)"), W, Slot), CalyxWeapons::Get(Act).CooldownSec > 0.0f);
		}
	}
	for (int32 Slot = 0; Slot < CalyxWeapons::SkillSlotCount; ++Slot)
	{
		TestEqual(FString::Printf(TEXT("Legacy Spear Skill(%d) parity"), Slot), CalyxWeapons::Skill(false, Slot), CalyxWeapons::Skill(ECalyxWeapon::Spear, Slot));
		TestEqual(FString::Printf(TEXT("Legacy Bow Skill(%d) parity"), Slot), CalyxWeapons::Skill(true, Slot), CalyxWeapons::Skill(ECalyxWeapon::Bow, Slot));
	}

	// Spot-check native units on all 18 new moves
	{
		const FCalMove& Swing = CalyxWeapons::Get(ECalAction::MaulSwing);
		TestEqualSensitive(TEXT("MaulSwing Name"), FString(Swing.Name), FString(TEXT("Maul Swing")));
		TestEqual(TEXT("MaulSwing Damage"), Swing.Damage, InFile(TEXT("maulSwing"), TEXT("damage")));
		TestEqual(TEXT("MaulSwing ReachCm"), Swing.ReachCm, 310.0f, 1e-3f);
		TestEqual(TEXT("MaulSwing HalfAngleDeg"), Swing.HalfAngleDeg, FMath::RadiansToDegrees(0.95f), 1e-3f);
		TestEqual(TEXT("MaulSwing DurationSec"), Swing.DurationSec, Swing.WindupSec + Swing.ActiveSec + Swing.RecoverySec, 1e-5f);

		const FCalMove& Smash = CalyxWeapons::Get(ECalAction::MaulSmash);
		TestEqualSensitive(TEXT("MaulSmash Name"), FString(Smash.Name), FString(TEXT("Maul Smash")));
		TestEqual(TEXT("MaulSmash Damage"), Smash.Damage, InFile(TEXT("maulSmash"), TEXT("maxDamage")));
		TestEqual(TEXT("MaulSmash ReachCm"), Smash.ReachCm, 340.0f, 1e-3f);
		TestEqual(TEXT("MaulSmash StaggerDelaySec"), Smash.StaggerDelaySec, 1.4f, 1e-5f);

		const FCalMove& Cleave = CalyxWeapons::Get(ECalAction::Cleave);
		TestEqualSensitive(TEXT("Cleave Name"), FString(Cleave.Name), FString(TEXT("Rending Cleave")));
		TestEqual(TEXT("Cleave CooldownSec"), Cleave.CooldownSec, 6.0f, 1e-5f);
		TestEqual(TEXT("Cleave Damage"), Cleave.Damage, InFile(TEXT("cleave"), TEXT("damage")));
		TestEqual(TEXT("Cleave ReachCm"), Cleave.ReachCm, 380.0f, 1e-3f);
		TestEqual(TEXT("Cleave ExposedSec"), Cleave.ExposedSec, 5.0f, 1e-5f);

		const FCalMove& Whirlwind = CalyxWeapons::Get(ECalAction::Whirlwind);
		TestEqualSensitive(TEXT("Whirlwind Name"), FString(Whirlwind.Name), FString(TEXT("Whirlwind Surge")));
		TestEqual(TEXT("Whirlwind CooldownSec"), Whirlwind.CooldownSec, 8.0f, 1e-5f);
		TestEqual(TEXT("Whirlwind Damage"), Whirlwind.Damage, InFile(TEXT("whirlwind"), TEXT("tickDamage")));
		TestEqual(TEXT("Whirlwind RadiusCm"), Whirlwind.RadiusCm, 420.0f, 1e-3f);
		TestEqual(TEXT("Whirlwind ActiveSec"), Whirlwind.ActiveSec, 1.0f, 1e-5f);
		TestEqual(TEXT("Whirlwind DurationSec"), Whirlwind.DurationSec, 1.4f, 1e-5f);

		const FCalMove& Leap = CalyxWeapons::Get(ECalAction::Leap);
		TestEqualSensitive(TEXT("Leap Name"), FString(Leap.Name), FString(TEXT("Breaker Leap")));
		TestEqual(TEXT("Leap CooldownSec"), Leap.CooldownSec, 8.5f, 1e-5f);
		TestEqual(TEXT("Leap Damage"), Leap.Damage, InFile(TEXT("leap"), TEXT("damage")));
		TestEqual(TEXT("Leap ReachCm"), Leap.ReachCm, 750.0f, 1e-3f);
		TestEqual(TEXT("Leap RadiusCm"), Leap.RadiusCm, 360.0f, 1e-3f);
		TestEqual(TEXT("Leap SpeedCmPerSec"), Leap.SpeedCmPerSec, 1400.0f, 1e-3f);
		TestEqual(TEXT("Leap StaggerDelaySec"), Leap.StaggerDelaySec, 1.8f, 1e-5f);

		const FCalMove& Overdrive = CalyxWeapons::Get(ECalAction::Overdrive);
		TestEqualSensitive(TEXT("Overdrive Name"), FString(Overdrive.Name), FString(TEXT("Overdrive")));
		TestEqual(TEXT("Overdrive CooldownSec"), Overdrive.CooldownSec, 14.0f, 1e-5f);
		TestEqual(TEXT("Overdrive FieldDurationSec"), Overdrive.FieldDurationSec, 6.0f, 1e-5f);

		const FCalMove& PulseBolt = CalyxWeapons::Get(ECalAction::PulseBolt);
		TestEqual(TEXT("PulseBolt Damage"), PulseBolt.Damage, InFile(TEXT("pulseBolt"), TEXT("damage")));
		TestEqual(TEXT("PulseBolt SpeedCmPerSec"), PulseBolt.SpeedCmPerSec, 3400.0f, 1e-3f);
		TestEqual(TEXT("PulseBolt ProjectileCount"), PulseBolt.ProjectileCount, 1);

		const FCalMove& PulseLob = CalyxWeapons::Get(ECalAction::PulseLob);
		TestEqual(TEXT("PulseLob Damage"), PulseLob.Damage, InFile(TEXT("pulseLob"), TEXT("maxDamage")));
		TestEqual(TEXT("PulseLob SpeedCmPerSec"), PulseLob.SpeedCmPerSec, 2800.0f, 1e-3f);
		TestEqual(TEXT("PulseLob RadiusCm"), PulseLob.RadiusCm, 400.0f, 1e-3f);
		TestEqual(TEXT("PulseLob ProjectileCount"), PulseLob.ProjectileCount, 1);

		const FCalMove& Blaze = CalyxWeapons::Get(ECalAction::Blaze);
		TestEqualSensitive(TEXT("Blaze Name"), FString(Blaze.Name), FString(TEXT("Blaze Bomb")));
		TestEqual(TEXT("Blaze Damage"), Blaze.Damage, InFile(TEXT("blaze"), TEXT("damage")));
		TestEqual(TEXT("Blaze RadiusCm"), Blaze.RadiusCm, 400.0f, 1e-3f);
		TestEqual(TEXT("Blaze FieldDurationSec"), Blaze.FieldDurationSec, 4.0f, 1e-5f);
		TestEqual(TEXT("Blaze BurnDamage"), Blaze.BurnDamage, InFile(TEXT("blaze"), TEXT("burnDamage")));
		TestEqual(TEXT("Blaze BurnIntervalSec"), Blaze.BurnIntervalSec, 0.8f, 1e-5f);
		TestEqual(TEXT("Blaze BurnTicks"), Blaze.BurnTicks, 5);

		const FCalMove& Tether = CalyxWeapons::Get(ECalAction::Tether);
		TestEqualSensitive(TEXT("Tether Name"), FString(Tether.Name), FString(TEXT("Shock Tether")));
		TestEqual(TEXT("Tether Damage"), Tether.Damage, InFile(TEXT("tether"), TEXT("damage")));
		TestEqual(TEXT("Tether SpeedCmPerSec"), Tether.SpeedCmPerSec, 3400.0f, 1e-3f);
		TestEqual(TEXT("Tether FieldDurationSec"), Tether.FieldDurationSec, 3.5f, 1e-5f);
		TestEqual(TEXT("Tether StaggerDelaySec"), Tether.StaggerDelaySec, 1.5f, 1e-5f);

		const FCalMove& Nova = CalyxWeapons::Get(ECalAction::Nova);
		TestEqualSensitive(TEXT("Nova Name"), FString(Nova.Name), FString(TEXT("Cryo Nova")));
		TestEqual(TEXT("Nova Damage"), Nova.Damage, InFile(TEXT("nova"), TEXT("damage")));
		TestEqual(TEXT("Nova ReachCm"), Nova.ReachCm, 2000.0f, 1e-3f);
		TestEqual(TEXT("Nova RadiusCm"), Nova.RadiusCm, 450.0f, 1e-3f);
		TestEqual(TEXT("Nova ExposedSec"), Nova.ExposedSec, 6.0f, 1e-5f);
		TestEqual(TEXT("Nova ChillDelaySec"), Nova.ChillDelaySec, 0.3f, 1e-5f);

		const FCalMove& Beam = CalyxWeapons::Get(ECalAction::Beam);
		TestEqualSensitive(TEXT("Beam Name"), FString(Beam.Name), FString(TEXT("Overload Beam")));
		TestEqual(TEXT("Beam Damage"), Beam.Damage, InFile(TEXT("beam"), TEXT("tickDamage")));
		TestEqual(TEXT("Beam ReachCm"), Beam.ReachCm, 2200.0f, 1e-3f);
		TestEqual(TEXT("Beam RadiusCm"), Beam.RadiusCm, 85.0f, 1e-3f);
		TestEqual(TEXT("Beam ActiveSec"), Beam.ActiveSec, 1.6f, 1e-5f);
		TestEqual(TEXT("Beam DurationSec"), Beam.DurationSec, 2.1f, 1e-5f);

		const FCalMove& MenderBolt = CalyxWeapons::Get(ECalAction::MenderBolt);
		TestEqual(TEXT("MenderBolt Damage"), MenderBolt.Damage, InFile(TEXT("menderBolt"), TEXT("damage")));
		TestEqual(TEXT("MenderBolt SpeedCmPerSec"), MenderBolt.SpeedCmPerSec, 3200.0f, 1e-3f);
		TestEqual(TEXT("MenderBolt ProjectileCount"), MenderBolt.ProjectileCount, 1);

		const FCalMove& HealBeam = CalyxWeapons::Get(ECalAction::HealBeam);
		TestEqual(TEXT("HealBeam Damage"), HealBeam.Damage, 0);
		TestEqual(TEXT("HealBeam ReachCm"), HealBeam.ReachCm, 1800.0f, 1e-3f);
		TestEqual(TEXT("HealBeam ActiveSec"), HealBeam.ActiveSec, 0.25f, 1e-5f);

		const FCalMove& Circle = CalyxWeapons::Get(ECalAction::Circle);
		TestEqualSensitive(TEXT("Circle Name"), FString(Circle.Name), FString(TEXT("Verdant Circle")));
		TestEqual(TEXT("Circle RadiusCm"), Circle.RadiusCm, 500.0f, 1e-3f);
		TestEqual(TEXT("Circle FieldDurationSec"), Circle.FieldDurationSec, 6.0f, 1e-5f);

		const FCalMove& Purge = CalyxWeapons::Get(ECalAction::Purge);
		TestEqualSensitive(TEXT("Purge Name"), FString(Purge.Name), FString(TEXT("Purge Pulse")));
		TestEqual(TEXT("Purge RadiusCm"), Purge.RadiusCm, 650.0f, 1e-3f);

		const FCalMove& Mark = CalyxWeapons::Get(ECalAction::Mark);
		TestEqualSensitive(TEXT("Mark Name"), FString(Mark.Name), FString(TEXT("Hunter's Mark")));
		TestEqual(TEXT("Mark ReachCm"), Mark.ReachCm, 2800.0f, 1e-3f);
		TestEqual(TEXT("Mark ExposedSec"), Mark.ExposedSec, 8.0f, 1e-5f);

		const FCalMove& Beacon = CalyxWeapons::Get(ECalAction::Beacon);
		TestEqualSensitive(TEXT("Beacon Name"), FString(Beacon.Name), FString(TEXT("Revive Beacon")));
		TestEqual(TEXT("Beacon ReachCm"), Beacon.ReachCm, 2000.0f, 1e-3f);
		TestEqual(TEXT("Beacon RadiusCm"), Beacon.RadiusCm, 400.0f, 1e-3f);
		TestEqual(TEXT("Beacon ShieldSec"), Beacon.ShieldSec, 3.5f, 1e-5f);
		TestEqual(TEXT("Beacon FieldDurationSec"), Beacon.FieldDurationSec, 6.0f, 1e-5f);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCalyxWeaponDataTicksVsSingleHitsTest,
	"Calyx.Weapons.TicksVsSingleHits",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCalyxWeaponDataTicksVsSingleHitsTest::RunTest(const FString& Parameters)
{
	// 1. Single-hit new offensive moves deal full damage in one impact with zero burn/blast ticks.
	const ECalAction SingleHitNewMoves[] = {
		ECalAction::MaulSwing,
		ECalAction::MaulSmash,
		ECalAction::Cleave,
		ECalAction::Leap,
		ECalAction::PulseBolt,
		ECalAction::PulseLob,
		ECalAction::Tether,
		ECalAction::Nova,
		ECalAction::MenderBolt,
	};
	for (const ECalAction Act : SingleHitNewMoves)
	{
		const FCalMove& Move = CalyxWeapons::Get(Act);
		TestTrue(FString::Printf(TEXT("Single-hit %s Damage > 0"), Move.Name), Move.Damage > 0);
		TestEqual(FString::Printf(TEXT("Single-hit %s BurnDamage == 0"), Move.Name), Move.BurnDamage, 0);
		TestEqual(FString::Printf(TEXT("Single-hit %s BurnTicks == 0"), Move.Name), Move.BurnTicks, 0);
		TestEqual(FString::Printf(TEXT("Single-hit %s BlastDamage == 0"), Move.Name), Move.BlastDamage, 0);
		TestEqual(FString::Printf(TEXT("Single-hit %s RecoveryStartSec == Windup+Active"), Move.Name),
			Move.RecoveryStartSec, Move.WindupSec + Move.ActiveSec, 1e-5f);
		TestEqual(FString::Printf(TEXT("Single-hit %s DurationSec == Windup+Active+Recovery"), Move.Name),
			Move.DurationSec, Move.WindupSec + Move.ActiveSec + Move.RecoverySec, 1e-5f);
	}

	// 2. Repeated-tick damage moves store per-tick damage (strictly below comparable single-hit burst),
	//    sum to a higher full-channel/full-pool total, and fit all ticks inside their active/field window.
	{
		const FCalMove& Whirlwind = CalyxWeapons::Get(ECalAction::Whirlwind);
		const FCalMove& Cleave = CalyxWeapons::Get(ECalAction::Cleave);
		const FCalMaulWhirlwind& Ww = CalyxWeapons::Maul().Whirlwind;
		TestEqual(TEXT("Whirlwind Move.Damage == per-tick damage"), Whirlwind.Damage, Ww.TickDamage);
		TestEqual(TEXT("Whirlwind BurnTicks == 0 (melee spin, not fire DoT)"), Whirlwind.BurnTicks, 0);
		TestTrue(TEXT("Whirlwind has multiple ticks"), Ww.TickCount > 1);
		TestTrue(TEXT("Whirlwind per-tick < single-hit Cleave"), Ww.TickDamage < Cleave.Damage);
		TestTrue(TEXT("Whirlwind full spin > single-hit Cleave"), Ww.TickDamage * Ww.TickCount > Cleave.Damage);
		TestTrue(TEXT("Whirlwind ticks fit inside ActiveSec"),
			static_cast<float>(Ww.TickCount) * Ww.TickIntervalSec <= Whirlwind.ActiveSec + 1e-5f);
	}

	{
		const FCalMove& Blaze = CalyxWeapons::Get(ECalAction::Blaze);
		const FCalMove& Nova = CalyxWeapons::Get(ECalAction::Nova);
		const FCalPulseBlaze& Bl = CalyxWeapons::Pulse().Blaze;
		TestEqual(TEXT("Blaze Move.BurnDamage == PoolTickDamage"), Blaze.BurnDamage, Bl.PoolTickDamage);
		TestEqual(TEXT("Blaze Move.BurnTicks == PoolTicks"), Blaze.BurnTicks, Bl.PoolTicks);
		TestEqual(TEXT("Blaze Move.BurnIntervalSec == PoolTickIntervalSec"), Blaze.BurnIntervalSec, Bl.PoolTickIntervalSec, 1e-5f);
		TestTrue(TEXT("Blaze has multiple pool ticks"), Bl.PoolTicks > 1);
		TestTrue(TEXT("Blaze direct impact < single-hit Nova"), Blaze.Damage < Nova.Damage);
		TestTrue(TEXT("Blaze per-tick burn < single-hit Nova"), Bl.PoolTickDamage < Nova.Damage);
		const int32 BlazeTotal = Blaze.Damage + Bl.PoolTickDamage * Bl.PoolTicks;
		TestTrue(TEXT("Blaze full total > single-hit Nova"), BlazeTotal > Nova.Damage);
		TestTrue(TEXT("Blaze pool ticks fit inside FieldDurationSec"),
			static_cast<float>(Bl.PoolTicks) * Bl.PoolTickIntervalSec <= Blaze.FieldDurationSec + 1e-5f);
	}

	{
		const FCalMove& Beam = CalyxWeapons::Get(ECalAction::Beam);
		const FCalMove& Bolt = CalyxWeapons::Get(ECalAction::PulseBolt);
		const FCalMove& Lob = CalyxWeapons::Get(ECalAction::PulseLob);
		const FCalPulseBeam& Bm = CalyxWeapons::Pulse().Beam;
		TestEqual(TEXT("Beam Move.Damage == per-tick damage"), Beam.Damage, Bm.TickDamage);
		TestEqual(TEXT("Beam BurnTicks == 0 (channeled energy, not fire DoT)"), Beam.BurnTicks, 0);
		TestTrue(TEXT("Beam has multiple ticks"), Bm.TickCount > 1);
		TestTrue(TEXT("Beam per-tick < single-hit PulseBolt"), Bm.TickDamage < Bolt.Damage);
		TestTrue(TEXT("Beam full channel > single-hit PulseLob"), Bm.TickDamage * Bm.TickCount > Lob.Damage);
		TestTrue(TEXT("Beam ticks fit inside ActiveSec"),
			static_cast<float>(Bm.TickCount) * Bm.TickIntervalSec <= Beam.ActiveSec + 1e-5f);
	}

	// 3. Repeated-tick healing vs single burst heal, plus zero-damage utility/support moves.
	{
		const FCalMender& Mender = CalyxWeapons::Mender();
		const FCalMove& Circle = CalyxWeapons::Get(ECalAction::Circle);
		TestTrue(TEXT("HealBeam per-tick < Purge single burst"), Mender.HealBeam.HealPerTick < Mender.Purge.BurstHeal);
		TestTrue(TEXT("Circle per-tick < Purge single burst"), Mender.Circle.HealPerTick < Mender.Purge.BurstHeal);
		TestTrue(TEXT("Circle has multiple ticks"), Mender.Circle.TickCount > 1);
		TestEqual(TEXT("Circle total heal"), Mender.Circle.HealPerTick * Mender.Circle.TickCount, 60);
		TestTrue(TEXT("Circle full HoT > Purge single burst"), Mender.Circle.HealPerTick * Mender.Circle.TickCount > Mender.Purge.BurstHeal);
		TestTrue(TEXT("Circle heal ticks fit inside FieldDurationSec"),
			static_cast<float>(Mender.Circle.TickCount) * Mender.Circle.TickIntervalSec <= Circle.FieldDurationSec + 1e-5f);

		const ECalAction ZeroDamageMoves[] = {
			ECalAction::Dome,
			ECalAction::Overdrive,
			ECalAction::HealBeam,
			ECalAction::Circle,
			ECalAction::Purge,
			ECalAction::Mark,
			ECalAction::Beacon,
		};
		for (const ECalAction Act : ZeroDamageMoves)
		{
			const FCalMove& Move = CalyxWeapons::Get(Act);
			TestEqual(FString::Printf(TEXT("Zero-damage move %s Damage == 0"), Move.Name), Move.Damage, 0);
			TestEqual(FString::Printf(TEXT("Zero-damage move %s BurnDamage == 0"), Move.Name), Move.BurnDamage, 0);
			TestEqual(FString::Printf(TEXT("Zero-damage move %s BurnTicks == 0"), Move.Name), Move.BurnTicks, 0);
			TestEqual(FString::Printf(TEXT("Zero-damage move %s BlastDamage == 0"), Move.Name), Move.BlastDamage, 0);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
