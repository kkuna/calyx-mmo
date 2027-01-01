// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Weapons.json
// Generator: python game/unreal/scripts/weapon_data.py
// Freshness check: python game/unreal/scripts/weapon_data.py --check

#include "CalyxWeaponData.h"
#include "Calyx.h"

namespace
{
constexpr FCalTiming GTiming{
	.TickSec = 0.05f,
	.InputBufferSec = 0.18f,
	.SwapDurationSec = 0.5f,
	.AutoHolsterSec = 5.0f,
	.RollIFrameTicks = 7,
	.RollIFrameSec = 0.35f,
};

constexpr FCalFighter GFighter{
	.MaxHp = 100,
	.RegenDelaySec = 4.0f,
	.RegenPerTick = 1,
	.RegenPerSec = 20.0f,
	.NonlethalRecoverySec = 1.5f,
	.HurtDurationSec = 0.2f,
};

constexpr FCalTarget GTarget{
	.MaxHp = 500,
	.RespawnSec = 4.0f,
	.EngageTimeoutSec = 9.0f,
	.PulseCooldownSec = 2.6f,
	.PulseDamage = 25,
	.ExposedMultiplier = 1.5f,
	.QuietHealDelaySec = 2.0f,
	.DisengageHealPerTick = 3,
	.DisengageHealPerSec = 60.0f,
};

constexpr FCalSpear GSpear{
	.Name = TEXT("Arc-Spear & Kinetic Shield"),
	.Role = TEXT("Vanguard"),
	.ComboResetSec = 0.75f,
	.Guard = FCalGuard{
		.RaiseSec = 0.15f,
		.DamageMultiplier = 0.2f,
		.BlockChargeGain = 30,
	},
};

constexpr FCalBow GBow{
	.Name = TEXT("Hunter Bow"),
	.Role = TEXT("Precision"),
	.Draw = FCalBowDraw{
		.FullDrawSec = 0.65f,
		.MinTapDraw = 0.1f,
		.MinDamage = 20,
		.MaxDamage = 46,
		.MinSpeedCmPerSec = 3000.0f,
		.MaxSpeedCmPerSec = 4200.0f,
		.WeakMultiplier = 1.8f,
		.ZoomWeakMultiplier = 2.0f,
		.LooseDurationSec = 0.25f,
		.LooseRecoveryStartSec = 0.1f,
	},
};

constexpr FCalVolleyShot GVolleyShots[CalyxWeapons::VolleyShotCount] = {
	FCalVolleyShot{ .SpeedCmPerSec = 3800.0f, .YawOffsetDeg = 0.0f, .PitchOffsetDeg = 0.0f },
	FCalVolleyShot{ .SpeedCmPerSec = 3500.0f, .YawOffsetDeg = 1.4323945f, .PitchOffsetDeg = 0.5729578f },
	FCalVolleyShot{ .SpeedCmPerSec = 3200.0f, .YawOffsetDeg = -1.4323945f, .PitchOffsetDeg = 0.5729578f },
};

constexpr FCalVolleyShot GZeroVolleyShot{};

constexpr ECalAction GComboSteps[CalyxWeapons::ComboCount] = {
	ECalAction::Thrust1,
	ECalAction::Thrust2,
	ECalAction::Thrust3,
};

constexpr ECalAction GSpearSkills[CalyxWeapons::SkillSlotCount] = {
	ECalAction::Lunge,
	ECalAction::Taunt,
	ECalAction::Slam,
	ECalAction::Dome,
};

constexpr ECalAction GBowSkills[CalyxWeapons::SkillSlotCount] = {
	ECalAction::Fire,
	ECalAction::Frost,
	ECalAction::Tear,
	ECalAction::Volley,
};

constexpr FCalMove GMoves[CalyxWeapons::ActionCount] = {
	// None
	FCalMove{
		.Action = ECalAction::None, .Name = TEXT("None"), .bBow = false, .SkillSlot = -1,
		.Damage = 0, .CooldownSec = 0.0f, .WindupSec = 0.0f, .ActiveSec = 0.0f,
		.RecoveryStartSec = 0.0f, .RecoverySec = 0.0f, .DurationSec = 0.0f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Thrust1
	FCalMove{
		.Action = ECalAction::Thrust1, .Name = TEXT("Thrust 1"), .bBow = false, .SkillSlot = -1,
		.Damage = 22, .CooldownSec = 0.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.2f, .DurationSec = 0.35f, .ChainSec = 0.3f,
		.ReachCm = 270.0f, .HalfAngleDeg = 33.2315521f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 8, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Thrust2
	FCalMove{
		.Action = ECalAction::Thrust2, .Name = TEXT("Thrust 2"), .bBow = false, .SkillSlot = -1,
		.Damage = 26, .CooldownSec = 0.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.2f, .DurationSec = 0.35f, .ChainSec = 0.3f,
		.ReachCm = 285.0f, .HalfAngleDeg = 35.5233833f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 10, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Thrust3
	FCalMove{
		.Action = ECalAction::Thrust3, .Name = TEXT("Thrust 3"), .bBow = false, .SkillSlot = -1,
		.Damage = 42, .CooldownSec = 0.0f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.3f, .DurationSec = 0.5f, .ChainSec = 0.5f,
		.ReachCm = 320.0f, .HalfAngleDeg = 41.2529612f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 16, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Lunge
	FCalMove{
		.Action = ECalAction::Lunge, .Name = TEXT("Shock Lunge"), .bBow = false, .SkillSlot = 0,
		.Damage = 48, .CooldownSec = 5.5f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.25f, .DurationSec = 0.45f, .ChainSec = 0.0f,
		.ReachCm = 340.0f, .HalfAngleDeg = 42.9718346f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 18, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Taunt
	FCalMove{
		.Action = ECalAction::Taunt, .Name = TEXT("Pulse Taunt"), .bBow = false, .SkillSlot = 1,
		.Damage = 18, .CooldownSec = 8.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.25f, .DurationSec = 0.4f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 650.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 15, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 2.6f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Slam
	FCalMove{
		.Action = ECalAction::Slam, .Name = TEXT("Arc Slam"), .bBow = false, .SkillSlot = 2,
		.Damage = 55, .CooldownSec = 7.0f, .WindupSec = 0.2f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.25f, .RecoverySec = 0.3f, .DurationSec = 0.55f, .ChainSec = 0.0f,
		.ReachCm = 390.0f, .HalfAngleDeg = 60.1605685f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 12, .EmpoweredChargeCost = 30, .EmpoweredBonusDamage = 25,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 5.0f, .StaggerDelaySec = 2.2f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Dome
	FCalMove{
		.Action = ECalAction::Dome, .Name = TEXT("Aegis Dome"), .bBow = false, .SkillSlot = 3,
		.Damage = 0, .CooldownSec = 12.0f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.25f, .DurationSec = 0.45f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 450.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 3.5f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Arrow
	FCalMove{
		.Action = ECalAction::Arrow, .Name = TEXT("Arrow"), .bBow = true, .SkillSlot = -1,
		.Damage = 46, .CooldownSec = 0.0f, .WindupSec = 0.0f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.1f, .RecoverySec = 0.15f, .DurationSec = 0.25f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 4200.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Fire
	FCalMove{
		.Action = ECalAction::Fire, .Name = TEXT("Fire Arrow"), .bBow = true, .SkillSlot = 0,
		.Damage = 36, .CooldownSec = 6.0f, .WindupSec = 0.0f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.1f, .RecoverySec = 0.2f, .DurationSec = 0.3f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3800.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 12, .BurnIntervalSec = 0.75f, .BurnTicks = 4, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Frost
	FCalMove{
		.Action = ECalAction::Frost, .Name = TEXT("Frost Arrow"), .bBow = true, .SkillSlot = 1,
		.Damage = 32, .CooldownSec = 7.0f, .WindupSec = 0.0f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.1f, .RecoverySec = 0.2f, .DurationSec = 0.3f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3600.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 6.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.25f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Tear
	FCalMove{
		.Action = ECalAction::Tear, .Name = TEXT("Tearblast Shot"), .bBow = true, .SkillSlot = 2,
		.Damage = 42, .CooldownSec = 8.5f, .WindupSec = 0.0f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.1f, .RecoverySec = 0.25f, .DurationSec = 0.35f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3400.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 4.0f, .StaggerDelaySec = 1.8f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 34, .BlastDelaySec = 0.35f, .ProjectileCount = 1,
	},
	// Volley
	FCalMove{
		.Action = ECalAction::Volley, .Name = TEXT("Volley Rain"), .bBow = true, .SkillSlot = 3,
		.Damage = 24, .CooldownSec = 10.0f, .WindupSec = 0.0f, .ActiveSec = 0.15f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.25f, .DurationSec = 0.4f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3800.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 3,
	},
};

static_assert(UE_ARRAY_COUNT(GMoves) == CalyxWeapons::ActionCount);
static_assert(UE_ARRAY_COUNT(GComboSteps) == CalyxWeapons::ComboCount);
static_assert(UE_ARRAY_COUNT(GSpearSkills) == CalyxWeapons::SkillSlotCount);
static_assert(UE_ARRAY_COUNT(GBowSkills) == CalyxWeapons::SkillSlotCount);
static_assert(UE_ARRAY_COUNT(GVolleyShots) == CalyxWeapons::VolleyShotCount);
static_assert(GTiming.TickSec > 0.0f);
static_assert(GBow.Draw.MinDamage <= GBow.Draw.MaxDamage);
static_assert(GBow.Draw.MinSpeedCmPerSec <= GBow.Draw.MaxSpeedCmPerSec);
static_assert(GBow.Draw.MinTapDraw > 0.0f && GBow.Draw.MinTapDraw < 1.0f);
static_assert(GVolleyShots[0].SpeedCmPerSec == GMoves[static_cast<uint8>(ECalAction::Volley)].SpeedCmPerSec);
static_assert(GMoves[static_cast<uint8>(ECalAction::None)].Action == ECalAction::None);
static_assert(GMoves[static_cast<uint8>(ECalAction::Thrust1)].Action == ECalAction::Thrust1);
static_assert(GMoves[static_cast<uint8>(ECalAction::Thrust2)].Action == ECalAction::Thrust2);
static_assert(GMoves[static_cast<uint8>(ECalAction::Thrust3)].Action == ECalAction::Thrust3);
static_assert(GMoves[static_cast<uint8>(ECalAction::Lunge)].Action == ECalAction::Lunge);
static_assert(GMoves[static_cast<uint8>(ECalAction::Taunt)].Action == ECalAction::Taunt);
static_assert(GMoves[static_cast<uint8>(ECalAction::Slam)].Action == ECalAction::Slam);
static_assert(GMoves[static_cast<uint8>(ECalAction::Dome)].Action == ECalAction::Dome);
static_assert(GMoves[static_cast<uint8>(ECalAction::Arrow)].Action == ECalAction::Arrow);
static_assert(GMoves[static_cast<uint8>(ECalAction::Fire)].Action == ECalAction::Fire);
static_assert(GMoves[static_cast<uint8>(ECalAction::Frost)].Action == ECalAction::Frost);
static_assert(GMoves[static_cast<uint8>(ECalAction::Tear)].Action == ECalAction::Tear);
static_assert(GMoves[static_cast<uint8>(ECalAction::Volley)].Action == ECalAction::Volley);

float NormalizedDrawT(float DrawAlpha, const TCHAR* CallerName)
{
	if (!FMath::IsFinite(DrawAlpha))
	{
		UE_LOG(LogCalyx, Warning, TEXT("%s: non-finite DrawAlpha; clamping to 0.0"), CallerName);
		DrawAlpha = 0.0f;
	}
	const float Clamped = FMath::Clamp(FMath::Max(GBow.Draw.MinTapDraw, DrawAlpha), 0.0f, 1.0f);
	const float Denom = FMath::Max(1e-6f, 1.0f - GBow.Draw.MinTapDraw);
	return FMath::Clamp((Clamped - GBow.Draw.MinTapDraw) / Denom, 0.0f, 1.0f);
}
}

namespace CalyxWeapons
{
bool IsValid(ECalAction Action)
{
	return static_cast<uint8>(Action) < static_cast<uint8>(ActionCount);
}

const FCalMove& Get(ECalAction Action)
{
	const uint8 Index = static_cast<uint8>(Action);
	if (Index >= static_cast<uint8>(ActionCount))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Get: invalid ECalAction (%u); returning None"), static_cast<uint32>(Index));
		return GMoves[0];
	}
	return GMoves[Index];
}

ECalAction Skill(bool bBow, int32 Slot)
{
	if (Slot < 0 || Slot >= SkillSlotCount)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Skill: invalid slot %d for %s (expected 0..%d); returning None"), Slot, bBow ? TEXT("Bow") : TEXT("Spear"), SkillSlotCount - 1);
		return ECalAction::None;
	}
	return bBow ? GBowSkills[Slot] : GSpearSkills[Slot];
}

ECalAction ComboStep(int32 StepIndex)
{
	if (StepIndex < 0 || StepIndex >= ComboCount)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::ComboStep: invalid step %d (expected 0..%d); returning None"), StepIndex, ComboCount - 1);
		return ECalAction::None;
	}
	return GComboSteps[StepIndex];
}

bool IsBow(ECalAction Action)
{
	const uint8 Index = static_cast<uint8>(Action);
	if (Index >= static_cast<uint8>(ActionCount))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::IsBow: invalid ECalAction (%u); returning false"), static_cast<uint32>(Index));
		return false;
	}
	return GMoves[Index].bBow;
}

const FCalTiming& Timing()
{
	return GTiming;
}

const FCalFighter& Fighter()
{
	return GFighter;
}

const FCalTarget& Target()
{
	return GTarget;
}

const FCalSpear& Spear()
{
	return GSpear;
}

const FCalBow& Bow()
{
	return GBow;
}

const FCalBowDraw& Draw()
{
	return GBow.Draw;
}

TConstArrayView<FCalVolleyShot> VolleyShots()
{
	return TConstArrayView<FCalVolleyShot>(GVolleyShots, VolleyShotCount);
}

const FCalVolleyShot& VolleyShot(int32 Index)
{
	if (Index < 0 || Index >= VolleyShotCount)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::VolleyShot: invalid index %d (expected 0..%d); returning zeroed shot"), Index, VolleyShotCount - 1);
		return GZeroVolleyShot;
	}
	return GVolleyShots[Index];
}

int32 EvalDrawDamage(float DrawAlpha)
{
	const float T = NormalizedDrawT(DrawAlpha, TEXT("CalyxWeapons::EvalDrawDamage"));
	const float Raw = static_cast<float>(GBow.Draw.MinDamage)
		+ static_cast<float>(GBow.Draw.MaxDamage - GBow.Draw.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}

float EvalDrawSpeedCmPerSec(float DrawAlpha)
{
	const float T = NormalizedDrawT(DrawAlpha, TEXT("CalyxWeapons::EvalDrawSpeedCmPerSec"));
	return GBow.Draw.MinSpeedCmPerSec + (GBow.Draw.MaxSpeedCmPerSec - GBow.Draw.MinSpeedCmPerSec) * T;
}
}
