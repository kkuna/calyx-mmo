// AUTO-GENERATED FILE -- DO NOT EDIT BY HAND.
// Source: game/unreal/Calyx/Config/Weapons.json
// Generator: python game/unreal/scripts/weapon_data.py
// Freshness check: python game/unreal/scripts/weapon_data.py --check

#include "CalyxWeaponData.h"
#include "Calyx.h"
#include "CalyxPacing.h"

namespace
{
const FCalPacing GPacing{
	.AttackTimeScale = 1.0f,
	.SharedCooldownSec = 1.0f,
	.KeptPressSec = 0.3f,
	.FullDrawSec = 0.9f,
	.SnapDrawAt = 0.4f,
	.FullDrawAt = 0.9f,
	.SteadyDrawTimeScale = 0.8f,
	.SteadyWeakScale = 1.15f,
	.MeleeMoveShare = 0.35f,
	.CastMoveShare = 0.6f,
	.DrawnMoveShare = 0.45f,
	.ChargingMoveShare = 0.45f,
	.HealBeamMoveShare = 0.6f,
	.MeleeStepCm = 50.0f,
	.MeleeStepSpeedCmPerSec = 350.0f,
	.HeavyHitShare = 0.25f,
};

constexpr FCalTiming GTiming{
	.TickSec = 0.05f,
	.InputBufferSec = 0.3f,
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
		.FullDrawSec = 0.9f,
		.MinTapDraw = 0.4f,
		.MinDamage = 20,
		.MaxDamage = 51,
		.MinSpeedCmPerSec = 3000.0f,
		.MaxSpeedCmPerSec = 4200.0f,
		.WeakMultiplier = 1.75f,
		.ZoomWeakMultiplier = 1.85f,
		.LooseDurationSec = 0.35f,
		.LooseRecoveryStartSec = 0.1f,
	},
};

constexpr FCalMaul GMaul{
	.Name = TEXT("Shock-Maul"),
	.Role = TEXT("Bruiser"),
	.Charge = FCalMaulCharge{
		.FullChargeSec = 1.0f,
		.MinTapCharge = 0.15f,
		.MinDamage = 30,
		.MaxDamage = 82,
	},
	.Whirlwind = FCalMaulWhirlwind{
		.TickDamage = 14,
		.TickIntervalSec = 0.25f,
		.TickCount = 4,
		.MoveSpeedMultiplier = 0.75f,
	},
	.Leap = FCalMaulLeap{
		.SpeedCmPerSec = 1400.0f,
		.MaxDistanceCm = 750.0f,
		.ImpactRadiusCm = 360.0f,
		.PartTearMultiplier = 1.75f,
	},
	.Overdrive = FCalMaulOverdrive{
		.DurationSec = 6.0f,
		.AttackSpeedMultiplier = 1.35f,
		.BonusShockDamage = 4,
		.ShockBuildupPerHit = 25.0f,
	},
};

constexpr FCalPulse GPulse{
	.Name = TEXT("Pulse Staff"),
	.Role = TEXT("Control"),
	.Charge = FCalPulseCharge{
		.FullChargeSec = 1.0f,
		.MinTapCharge = 0.15f,
		.MinDamage = 18,
		.MaxDamage = 62,
		.MinSpeedCmPerSec = 1800.0f,
		.MaxSpeedCmPerSec = 2800.0f,
		.MinRadiusCm = 250.0f,
		.MaxRadiusCm = 400.0f,
	},
	.Blaze = FCalPulseBlaze{
		.PoolTickDamage = 9,
		.PoolTickIntervalSec = 0.8f,
		.PoolTicks = 5,
		.FireBuildupPerTick = 20.0f,
	},
	.Tether = FCalPulseTether{
		.RootSec = 2.0f,
		.SlowSec = 3.5f,
		.SlowMultiplier = 0.45f,
		.ShockBuildup = 55.0f,
	},
	.Nova = FCalPulseNova{
		.FrostBuildup = 65.0f,
	},
	.Beam = FCalPulseBeam{
		.TickDamage = 11,
		.TickIntervalSec = 0.2f,
		.TickCount = 8,
		.RangeCm = 2200.0f,
		.WidthCm = 85.0f,
		.ShockBuildupPerTick = 10.0f,
	},
};

constexpr FCalMender GMender{
	.Name = TEXT("Mender's Staff"),
	.Role = TEXT("Support"),
	.HealBeam = FCalMenderHealBeam{
		.HealPerTick = 8,
		.TickIntervalSec = 0.25f,
		.RangeCm = 1800.0f,
		.HalfAngleDeg = 25.7831008f,
		.ThreatPerHeal = 0.35f,
	},
	.Circle = FCalMenderCircle{
		.HealPerTick = 10,
		.TickIntervalSec = 1.0f,
		.TickCount = 6,
		.RangeCm = 1400.0f,
		.RadiusCm = 500.0f,
		.DurationSec = 6.0f,
		.ThreatPerHeal = 0.35f,
	},
	.Purge = FCalMenderPurge{
		.BurstHeal = 28,
		.RadiusCm = 650.0f,
		.ThreatPerHeal = 0.35f,
	},
	.Mark = FCalMenderMark{
		.RangeCm = 2800.0f,
		.DurationSec = 8.0f,
		.PartyDamageMultiplier = 1.2f,
	},
	.Beacon = FCalMenderBeacon{
		.RangeCm = 2000.0f,
		.RadiusCm = 400.0f,
		.ShieldSec = 3.5f,
		.DurationSec = 6.0f,
		.ReviveSpeedMultiplier = 2.0f,
		.ReviveHealBonus = 15,
	},
};

constexpr FCalWeaponInfo GWeaponInfos[CalyxRoster::WeaponCount] = {
	FCalWeaponInfo{
		.Weapon = ECalyxWeapon::Spear,
		.Name = GSpear.Name,
		.Role = GSpear.Role,
		.PrimaryAction = ECalAction::Thrust1,
		.SecondaryAction = ECalAction::None,
	},
	FCalWeaponInfo{
		.Weapon = ECalyxWeapon::Bow,
		.Name = GBow.Name,
		.Role = GBow.Role,
		.PrimaryAction = ECalAction::Arrow,
		.SecondaryAction = ECalAction::None,
	},
	FCalWeaponInfo{
		.Weapon = ECalyxWeapon::Maul,
		.Name = GMaul.Name,
		.Role = GMaul.Role,
		.PrimaryAction = ECalAction::MaulSwing,
		.SecondaryAction = ECalAction::MaulSmash,
	},
	FCalWeaponInfo{
		.Weapon = ECalyxWeapon::Pulse,
		.Name = GPulse.Name,
		.Role = GPulse.Role,
		.PrimaryAction = ECalAction::PulseBolt,
		.SecondaryAction = ECalAction::PulseLob,
	},
	FCalWeaponInfo{
		.Weapon = ECalyxWeapon::Mender,
		.Name = GMender.Name,
		.Role = GMender.Role,
		.PrimaryAction = ECalAction::MenderBolt,
		.SecondaryAction = ECalAction::HealBeam,
	},
};

constexpr FCalWeaponInfo GInvalidWeaponInfo{};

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

constexpr ECalAction GWeaponSkills[CalyxRoster::WeaponCount][CalyxWeapons::SkillSlotCount] = {
	// Spear
	{ ECalAction::Lunge, ECalAction::Taunt, ECalAction::Slam, ECalAction::Dome },
	// Bow
	{ ECalAction::Fire, ECalAction::Frost, ECalAction::Tear, ECalAction::Volley },
	// Maul
	{ ECalAction::Cleave, ECalAction::Whirlwind, ECalAction::Leap, ECalAction::Overdrive },
	// Pulse
	{ ECalAction::Blaze, ECalAction::Tether, ECalAction::Nova, ECalAction::Beam },
	// Mender
	{ ECalAction::Circle, ECalAction::Purge, ECalAction::Mark, ECalAction::Beacon },
};

constexpr ECalAction GPrimaryActions[CalyxRoster::WeaponCount] = {
	ECalAction::Thrust1,
	ECalAction::Arrow,
	ECalAction::MaulSwing,
	ECalAction::PulseBolt,
	ECalAction::MenderBolt,
};

constexpr ECalAction GSecondaryActions[CalyxRoster::WeaponCount] = {
	ECalAction::None,
	ECalAction::None,
	ECalAction::MaulSmash,
	ECalAction::PulseLob,
	ECalAction::HealBeam,
};

constexpr ECalyxWeapon GActionWeapons[CalyxWeapons::ActionCount] = {
	ECalyxWeapon::Spear, // 0: None
	ECalyxWeapon::Spear, // 1: Thrust1
	ECalyxWeapon::Spear, // 2: Thrust2
	ECalyxWeapon::Spear, // 3: Thrust3
	ECalyxWeapon::Spear, // 4: Lunge
	ECalyxWeapon::Spear, // 5: Taunt
	ECalyxWeapon::Spear, // 6: Slam
	ECalyxWeapon::Spear, // 7: Dome
	ECalyxWeapon::Bow, // 8: Arrow
	ECalyxWeapon::Bow, // 9: Fire
	ECalyxWeapon::Bow, // 10: Frost
	ECalyxWeapon::Bow, // 11: Tear
	ECalyxWeapon::Bow, // 12: Volley
	ECalyxWeapon::Maul, // 13: MaulSwing
	ECalyxWeapon::Maul, // 14: MaulSmash
	ECalyxWeapon::Maul, // 15: Cleave
	ECalyxWeapon::Maul, // 16: Whirlwind
	ECalyxWeapon::Maul, // 17: Leap
	ECalyxWeapon::Maul, // 18: Overdrive
	ECalyxWeapon::Pulse, // 19: PulseBolt
	ECalyxWeapon::Pulse, // 20: PulseLob
	ECalyxWeapon::Pulse, // 21: Blaze
	ECalyxWeapon::Pulse, // 22: Tether
	ECalyxWeapon::Pulse, // 23: Nova
	ECalyxWeapon::Pulse, // 24: Beam
	ECalyxWeapon::Mender, // 25: MenderBolt
	ECalyxWeapon::Mender, // 26: HealBeam
	ECalyxWeapon::Mender, // 27: Circle
	ECalyxWeapon::Mender, // 28: Purge
	ECalyxWeapon::Mender, // 29: Mark
	ECalyxWeapon::Mender, // 30: Beacon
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
		.Damage = 18, .CooldownSec = 0.0f, .WindupSec = 0.2f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.25f, .RecoverySec = 0.35f, .DurationSec = 0.6f, .ChainSec = 0.6f,
		.ReachCm = 270.0f, .HalfAngleDeg = 33.2315521f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 8, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Thrust2
	FCalMove{
		.Action = ECalAction::Thrust2, .Name = TEXT("Thrust 2"), .bBow = false, .SkillSlot = -1,
		.Damage = 22, .CooldownSec = 0.0f, .WindupSec = 0.2f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.25f, .RecoverySec = 0.35f, .DurationSec = 0.6f, .ChainSec = 0.6f,
		.ReachCm = 285.0f, .HalfAngleDeg = 35.5233833f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 10, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Thrust3
	FCalMove{
		.Action = ECalAction::Thrust3, .Name = TEXT("Thrust 3"), .bBow = false, .SkillSlot = -1,
		.Damage = 36, .CooldownSec = 0.0f, .WindupSec = 0.3f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.35f, .RecoverySec = 0.55f, .DurationSec = 0.9f, .ChainSec = 0.9f,
		.ReachCm = 320.0f, .HalfAngleDeg = 41.2529612f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 16, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Lunge
	FCalMove{
		.Action = ECalAction::Lunge, .Name = TEXT("Shock Lunge"), .bBow = false, .SkillSlot = 0,
		.Damage = 40, .CooldownSec = 5.5f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.25f, .DurationSec = 0.45f, .ChainSec = 0.0f,
		.ReachCm = 340.0f, .HalfAngleDeg = 42.9718346f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 18, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Taunt
	FCalMove{
		.Action = ECalAction::Taunt, .Name = TEXT("Pulse Taunt"), .bBow = false, .SkillSlot = 1,
		.Damage = 14, .CooldownSec = 8.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.25f, .DurationSec = 0.4f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 650.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 15, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 2.6f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Slam
	FCalMove{
		.Action = ECalAction::Slam, .Name = TEXT("Arc Slam"), .bBow = false, .SkillSlot = 2,
		.Damage = 48, .CooldownSec = 7.0f, .WindupSec = 0.2f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.25f, .RecoverySec = 0.3f, .DurationSec = 0.55f, .ChainSec = 0.0f,
		.ReachCm = 390.0f, .HalfAngleDeg = 60.1605685f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 12, .EmpoweredChargeCost = 30, .EmpoweredBonusDamage = 20,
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
		.Damage = 51, .CooldownSec = 0.0f, .WindupSec = 0.0f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.1f, .RecoverySec = 0.25f, .DurationSec = 0.35f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 4200.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Fire
	FCalMove{
		.Action = ECalAction::Fire, .Name = TEXT("Fire Arrow"), .bBow = true, .SkillSlot = 0,
		.Damage = 36, .CooldownSec = 6.0f, .WindupSec = 0.5f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.6f, .RecoverySec = 0.25f, .DurationSec = 0.85f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3800.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 9, .BurnIntervalSec = 0.75f, .BurnTicks = 4, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Frost
	FCalMove{
		.Action = ECalAction::Frost, .Name = TEXT("Frost Arrow"), .bBow = true, .SkillSlot = 1,
		.Damage = 32, .CooldownSec = 7.0f, .WindupSec = 0.5f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.6f, .RecoverySec = 0.25f, .DurationSec = 0.85f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3600.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 6.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.25f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Tear
	FCalMove{
		.Action = ECalAction::Tear, .Name = TEXT("Tearblast Shot"), .bBow = true, .SkillSlot = 2,
		.Damage = 42, .CooldownSec = 8.5f, .WindupSec = 0.5f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.6f, .RecoverySec = 0.25f, .DurationSec = 0.85f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3400.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 4.0f, .StaggerDelaySec = 1.8f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 28, .BlastDelaySec = 0.35f, .ProjectileCount = 1,
	},
	// Volley
	FCalMove{
		.Action = ECalAction::Volley, .Name = TEXT("Volley Rain"), .bBow = true, .SkillSlot = 3,
		.Damage = 24, .CooldownSec = 10.0f, .WindupSec = 0.8f, .ActiveSec = 0.15f,
		.RecoveryStartSec = 0.95f, .RecoverySec = 0.2f, .DurationSec = 1.15f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3800.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 3,
	},
	// MaulSwing
	FCalMove{
		.Action = ECalAction::MaulSwing, .Name = TEXT("Maul Swing"), .bBow = false, .SkillSlot = -1,
		.Damage = 48, .CooldownSec = 0.0f, .WindupSec = 0.4f, .ActiveSec = 0.08f,
		.RecoveryStartSec = 0.48f, .RecoverySec = 0.52f, .DurationSec = 1.0f, .ChainSec = 0.0f,
		.ReachCm = 310.0f, .HalfAngleDeg = 54.4309905f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// MaulSmash
	FCalMove{
		.Action = ECalAction::MaulSmash, .Name = TEXT("Maul Smash"), .bBow = false, .SkillSlot = -1,
		.Damage = 82, .CooldownSec = 0.0f, .WindupSec = 0.25f, .ActiveSec = 0.06f,
		.RecoveryStartSec = 0.31f, .RecoverySec = 0.39f, .DurationSec = 0.7f, .ChainSec = 0.0f,
		.ReachCm = 340.0f, .HalfAngleDeg = 48.7014126f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 1.4f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Cleave
	FCalMove{
		.Action = ECalAction::Cleave, .Name = TEXT("Rending Cleave"), .bBow = false, .SkillSlot = 0,
		.Damage = 46, .CooldownSec = 6.0f, .WindupSec = 0.18f, .ActiveSec = 0.06f,
		.RecoveryStartSec = 0.24f, .RecoverySec = 0.26f, .DurationSec = 0.5f, .ChainSec = 0.0f,
		.ReachCm = 380.0f, .HalfAngleDeg = 71.6197244f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 5.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Whirlwind
	FCalMove{
		.Action = ECalAction::Whirlwind, .Name = TEXT("Whirlwind Surge"), .bBow = false, .SkillSlot = 1,
		.Damage = 14, .CooldownSec = 8.0f, .WindupSec = 0.15f, .ActiveSec = 1.0f,
		.RecoveryStartSec = 1.15f, .RecoverySec = 0.25f, .DurationSec = 1.4f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 420.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Leap
	FCalMove{
		.Action = ECalAction::Leap, .Name = TEXT("Breaker Leap"), .bBow = false, .SkillSlot = 2,
		.Damage = 52, .CooldownSec = 8.5f, .WindupSec = 0.56f, .ActiveSec = 0.1f,
		.RecoveryStartSec = 0.66f, .RecoverySec = 0.3f, .DurationSec = 0.96f, .ChainSec = 0.0f,
		.ReachCm = 750.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 360.0f, .SpeedCmPerSec = 1400.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 1.8f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Overdrive
	FCalMove{
		.Action = ECalAction::Overdrive, .Name = TEXT("Overdrive"), .bBow = false, .SkillSlot = 3,
		.Damage = 0, .CooldownSec = 14.0f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.2f, .DurationSec = 0.4f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 6.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// PulseBolt
	FCalMove{
		.Action = ECalAction::PulseBolt, .Name = TEXT("Pulse Bolt"), .bBow = false, .SkillSlot = -1,
		.Damage = 37, .CooldownSec = 0.0f, .WindupSec = 0.4f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.45f, .RecoverySec = 0.45f, .DurationSec = 0.9f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3400.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// PulseLob
	FCalMove{
		.Action = ECalAction::PulseLob, .Name = TEXT("Pulse Lob"), .bBow = false, .SkillSlot = -1,
		.Damage = 62, .CooldownSec = 0.0f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.3f, .DurationSec = 0.5f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 400.0f, .SpeedCmPerSec = 2800.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Blaze
	FCalMove{
		.Action = ECalAction::Blaze, .Name = TEXT("Blaze Bomb"), .bBow = false, .SkillSlot = 0,
		.Damage = 24, .CooldownSec = 7.5f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.2f, .DurationSec = 0.35f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 400.0f, .SpeedCmPerSec = 2800.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 4.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 9, .BurnIntervalSec = 0.8f, .BurnTicks = 5, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Tether
	FCalMove{
		.Action = ECalAction::Tether, .Name = TEXT("Shock Tether"), .bBow = false, .SkillSlot = 1,
		.Damage = 24, .CooldownSec = 9.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.2f, .DurationSec = 0.35f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 350.0f, .SpeedCmPerSec = 3400.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 3.5f, .ExposedSec = 0.0f, .StaggerDelaySec = 1.5f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// Nova
	FCalMove{
		.Action = ECalAction::Nova, .Name = TEXT("Cryo Nova"), .bBow = false, .SkillSlot = 2,
		.Damage = 36, .CooldownSec = 8.5f, .WindupSec = 0.2f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.25f, .RecoverySec = 0.25f, .DurationSec = 0.5f, .ChainSec = 0.0f,
		.ReachCm = 2000.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 450.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 6.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.3f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Beam
	FCalMove{
		.Action = ECalAction::Beam, .Name = TEXT("Overload Beam"), .bBow = false, .SkillSlot = 3,
		.Damage = 11, .CooldownSec = 12.0f, .WindupSec = 0.2f, .ActiveSec = 1.6f,
		.RecoveryStartSec = 1.8f, .RecoverySec = 0.3f, .DurationSec = 2.1f, .ChainSec = 0.0f,
		.ReachCm = 2200.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 85.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// MenderBolt
	FCalMove{
		.Action = ECalAction::MenderBolt, .Name = TEXT("Mender Bolt"), .bBow = false, .SkillSlot = -1,
		.Damage = 19, .CooldownSec = 0.0f, .WindupSec = 0.4f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.45f, .RecoverySec = 0.45f, .DurationSec = 0.9f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 3200.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 1,
	},
	// HealBeam
	FCalMove{
		.Action = ECalAction::HealBeam, .Name = TEXT("Heal Beam"), .bBow = false, .SkillSlot = -1,
		.Damage = 0, .CooldownSec = 0.0f, .WindupSec = 0.1f, .ActiveSec = 0.25f,
		.RecoveryStartSec = 0.35f, .RecoverySec = 0.15f, .DurationSec = 0.5f, .ChainSec = 0.0f,
		.ReachCm = 1800.0f, .HalfAngleDeg = 25.7831008f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Circle
	FCalMove{
		.Action = ECalAction::Circle, .Name = TEXT("Verdant Circle"), .bBow = false, .SkillSlot = 0,
		.Damage = 0, .CooldownSec = 10.0f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.25f, .DurationSec = 0.45f, .ChainSec = 0.0f,
		.ReachCm = 1400.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 500.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 6.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Purge
	FCalMove{
		.Action = ECalAction::Purge, .Name = TEXT("Purge Pulse"), .bBow = false, .SkillSlot = 1,
		.Damage = 0, .CooldownSec = 9.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.25f, .DurationSec = 0.4f, .ChainSec = 0.0f,
		.ReachCm = 0.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 650.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Mark
	FCalMove{
		.Action = ECalAction::Mark, .Name = TEXT("Hunter's Mark"), .bBow = false, .SkillSlot = 2,
		.Damage = 0, .CooldownSec = 10.0f, .WindupSec = 0.1f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.15f, .RecoverySec = 0.2f, .DurationSec = 0.35f, .ChainSec = 0.0f,
		.ReachCm = 2800.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 0.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 0.0f, .FieldDurationSec = 0.0f, .ExposedSec = 8.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
	// Beacon
	FCalMove{
		.Action = ECalAction::Beacon, .Name = TEXT("Revive Beacon"), .bBow = false, .SkillSlot = 3,
		.Damage = 0, .CooldownSec = 18.0f, .WindupSec = 0.15f, .ActiveSec = 0.05f,
		.RecoveryStartSec = 0.2f, .RecoverySec = 0.25f, .DurationSec = 0.45f, .ChainSec = 0.0f,
		.ReachCm = 2000.0f, .HalfAngleDeg = 0.0f, .RadiusCm = 400.0f, .SpeedCmPerSec = 0.0f,
		.ChargeGain = 0, .EmpoweredChargeCost = 0, .EmpoweredBonusDamage = 0,
		.ShieldSec = 3.5f, .FieldDurationSec = 6.0f, .ExposedSec = 0.0f, .StaggerDelaySec = 0.0f, .ChillDelaySec = 0.0f,
		.BurnDamage = 0, .BurnIntervalSec = 0.0f, .BurnTicks = 0, .BlastDamage = 0, .BlastDelaySec = 0.0f, .ProjectileCount = 0,
	},
};

static_assert(CalyxWeapons::ActionCount == 31);
static_assert(CalyxRoster::WeaponCount == 5);
static_assert(UE_ARRAY_COUNT(GMoves) == CalyxWeapons::ActionCount);
static_assert(UE_ARRAY_COUNT(GActionWeapons) == CalyxWeapons::ActionCount);
static_assert(UE_ARRAY_COUNT(GWeaponSkills) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GWeaponSkills[0]) == CalyxWeapons::SkillSlotCount);
static_assert(UE_ARRAY_COUNT(GPrimaryActions) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GSecondaryActions) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GWeaponInfos) == CalyxRoster::WeaponCount);
static_assert(UE_ARRAY_COUNT(GComboSteps) == CalyxWeapons::ComboCount);
static_assert(UE_ARRAY_COUNT(GVolleyShots) == CalyxWeapons::VolleyShotCount);
static_assert(GTiming.TickSec > 0.0f);
static_assert(GBow.Draw.MinDamage <= GBow.Draw.MaxDamage);
static_assert(GBow.Draw.MinSpeedCmPerSec <= GBow.Draw.MaxSpeedCmPerSec);
static_assert(GBow.Draw.MinTapDraw > 0.0f && GBow.Draw.MinTapDraw < 1.0f);
static_assert(GMaul.Charge.MinDamage <= GMaul.Charge.MaxDamage);
static_assert(GMaul.Charge.MinTapCharge > 0.0f && GMaul.Charge.MinTapCharge < 1.0f);
static_assert(GPulse.Charge.MinDamage <= GPulse.Charge.MaxDamage);
static_assert(GPulse.Charge.MinSpeedCmPerSec <= GPulse.Charge.MaxSpeedCmPerSec);
static_assert(GPulse.Charge.MinRadiusCm <= GPulse.Charge.MaxRadiusCm);
static_assert(GPulse.Charge.MinTapCharge > 0.0f && GPulse.Charge.MinTapCharge < 1.0f);
static_assert(GVolleyShots[0].SpeedCmPerSec == GMoves[static_cast<uint8>(ECalAction::Volley)].SpeedCmPerSec);
static_assert(GMoves[static_cast<uint8>(ECalAction::MaulSmash)].Damage == GMaul.Charge.MaxDamage);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].Damage == GPulse.Charge.MaxDamage);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].SpeedCmPerSec == GPulse.Charge.MaxSpeedCmPerSec);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].RadiusCm == GPulse.Charge.MaxRadiusCm);
static_assert(GMoves[static_cast<uint8>(ECalAction::Whirlwind)].Damage == GMaul.Whirlwind.TickDamage);
static_assert(GMaul.Whirlwind.TickCount > 1 && GMaul.Whirlwind.TickDamage < GMoves[static_cast<uint8>(ECalAction::Cleave)].Damage);
static_assert(GMoves[static_cast<uint8>(ECalAction::Blaze)].BurnDamage == GPulse.Blaze.PoolTickDamage);
static_assert(GMoves[static_cast<uint8>(ECalAction::Blaze)].BurnTicks == GPulse.Blaze.PoolTicks);
static_assert(GMoves[static_cast<uint8>(ECalAction::Beam)].Damage == GPulse.Beam.TickDamage);
static_assert(GPulse.Beam.TickCount > 1 && GPulse.Beam.TickDamage < GMoves[static_cast<uint8>(ECalAction::PulseBolt)].Damage);
static_assert(GMoves[static_cast<uint8>(ECalAction::Overdrive)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::HealBeam)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Circle)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Purge)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Mark)].Damage == 0);
static_assert(GMoves[static_cast<uint8>(ECalAction::Beacon)].Damage == 0);
static_assert(GMender.Circle.TickCount > 1 && GMender.Circle.HealPerTick < GMender.Purge.BurstHeal);
static_assert(GMender.HealBeam.HealPerTick < GMender.Purge.BurstHeal);
static_assert(static_cast<uint8>(ECalAction::None) == 0u);
static_assert(GMoves[0].Action == ECalAction::None);
static_assert(static_cast<uint8>(ECalAction::Thrust1) == 1u);
static_assert(GMoves[1].Action == ECalAction::Thrust1);
static_assert(static_cast<uint8>(ECalAction::Thrust2) == 2u);
static_assert(GMoves[2].Action == ECalAction::Thrust2);
static_assert(static_cast<uint8>(ECalAction::Thrust3) == 3u);
static_assert(GMoves[3].Action == ECalAction::Thrust3);
static_assert(static_cast<uint8>(ECalAction::Lunge) == 4u);
static_assert(GMoves[4].Action == ECalAction::Lunge);
static_assert(static_cast<uint8>(ECalAction::Taunt) == 5u);
static_assert(GMoves[5].Action == ECalAction::Taunt);
static_assert(static_cast<uint8>(ECalAction::Slam) == 6u);
static_assert(GMoves[6].Action == ECalAction::Slam);
static_assert(static_cast<uint8>(ECalAction::Dome) == 7u);
static_assert(GMoves[7].Action == ECalAction::Dome);
static_assert(static_cast<uint8>(ECalAction::Arrow) == 8u);
static_assert(GMoves[8].Action == ECalAction::Arrow);
static_assert(static_cast<uint8>(ECalAction::Fire) == 9u);
static_assert(GMoves[9].Action == ECalAction::Fire);
static_assert(static_cast<uint8>(ECalAction::Frost) == 10u);
static_assert(GMoves[10].Action == ECalAction::Frost);
static_assert(static_cast<uint8>(ECalAction::Tear) == 11u);
static_assert(GMoves[11].Action == ECalAction::Tear);
static_assert(static_cast<uint8>(ECalAction::Volley) == 12u);
static_assert(GMoves[12].Action == ECalAction::Volley);
static_assert(static_cast<uint8>(ECalAction::MaulSwing) == 13u);
static_assert(GMoves[13].Action == ECalAction::MaulSwing);
static_assert(static_cast<uint8>(ECalAction::MaulSmash) == 14u);
static_assert(GMoves[14].Action == ECalAction::MaulSmash);
static_assert(static_cast<uint8>(ECalAction::Cleave) == 15u);
static_assert(GMoves[15].Action == ECalAction::Cleave);
static_assert(static_cast<uint8>(ECalAction::Whirlwind) == 16u);
static_assert(GMoves[16].Action == ECalAction::Whirlwind);
static_assert(static_cast<uint8>(ECalAction::Leap) == 17u);
static_assert(GMoves[17].Action == ECalAction::Leap);
static_assert(static_cast<uint8>(ECalAction::Overdrive) == 18u);
static_assert(GMoves[18].Action == ECalAction::Overdrive);
static_assert(static_cast<uint8>(ECalAction::PulseBolt) == 19u);
static_assert(GMoves[19].Action == ECalAction::PulseBolt);
static_assert(static_cast<uint8>(ECalAction::PulseLob) == 20u);
static_assert(GMoves[20].Action == ECalAction::PulseLob);
static_assert(static_cast<uint8>(ECalAction::Blaze) == 21u);
static_assert(GMoves[21].Action == ECalAction::Blaze);
static_assert(static_cast<uint8>(ECalAction::Tether) == 22u);
static_assert(GMoves[22].Action == ECalAction::Tether);
static_assert(static_cast<uint8>(ECalAction::Nova) == 23u);
static_assert(GMoves[23].Action == ECalAction::Nova);
static_assert(static_cast<uint8>(ECalAction::Beam) == 24u);
static_assert(GMoves[24].Action == ECalAction::Beam);
static_assert(static_cast<uint8>(ECalAction::MenderBolt) == 25u);
static_assert(GMoves[25].Action == ECalAction::MenderBolt);
static_assert(static_cast<uint8>(ECalAction::HealBeam) == 26u);
static_assert(GMoves[26].Action == ECalAction::HealBeam);
static_assert(static_cast<uint8>(ECalAction::Circle) == 27u);
static_assert(GMoves[27].Action == ECalAction::Circle);
static_assert(static_cast<uint8>(ECalAction::Purge) == 28u);
static_assert(GMoves[28].Action == ECalAction::Purge);
static_assert(static_cast<uint8>(ECalAction::Mark) == 29u);
static_assert(GMoves[29].Action == ECalAction::Mark);
static_assert(static_cast<uint8>(ECalAction::Beacon) == 30u);
static_assert(GMoves[30].Action == ECalAction::Beacon);
static_assert(GMoves[static_cast<uint8>(ECalAction::None)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Thrust1)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Thrust2)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Thrust3)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Lunge)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Taunt)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Slam)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Dome)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Arrow)].bBow == true);
static_assert(GMoves[static_cast<uint8>(ECalAction::Fire)].bBow == true);
static_assert(GMoves[static_cast<uint8>(ECalAction::Frost)].bBow == true);
static_assert(GMoves[static_cast<uint8>(ECalAction::Tear)].bBow == true);
static_assert(GMoves[static_cast<uint8>(ECalAction::Volley)].bBow == true);
static_assert(GMoves[static_cast<uint8>(ECalAction::MaulSwing)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::MaulSmash)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Cleave)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Whirlwind)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Leap)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Overdrive)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseBolt)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::PulseLob)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Blaze)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Tether)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Nova)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Beam)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::MenderBolt)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::HealBeam)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Circle)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Purge)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Mark)].bBow == false);
static_assert(GMoves[static_cast<uint8>(ECalAction::Beacon)].bBow == false);

float NormalizedAlphaT(float Alpha, float MinTap, const TCHAR* CallerName)
{
	if (!FMath::IsFinite(Alpha))
	{
		UE_LOG(LogCalyx, Warning, TEXT("%s: non-finite charge alpha; clamping to 0.0"), CallerName);
		Alpha = 0.0f;
	}
	const float Clamped = FMath::Clamp(FMath::Max(MinTap, Alpha), 0.0f, 1.0f);
	const float Denom = FMath::Max(1e-6f, 1.0f - MinTap);
	return FMath::Clamp((Clamped - MinTap) / Denom, 0.0f, 1.0f);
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

ECalAction Skill(ECalyxWeapon Weapon, int32 Slot)
{
	if (!CalyxRoster::Valid(Weapon))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Skill: invalid ECalyxWeapon (%u); returning None"), static_cast<uint32>(Weapon));
		return ECalAction::None;
	}
	if (Slot < 0 || Slot >= SkillSlotCount)
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Skill: invalid slot %d for %s (expected 0..%d); returning None"), Slot, CalyxRoster::Label(Weapon), SkillSlotCount - 1);
		return ECalAction::None;
	}
	return GWeaponSkills[static_cast<uint8>(Weapon)][Slot];
}

ECalAction Skill(bool bBow, int32 Slot)
{
	return Skill(bBow ? ECalyxWeapon::Bow : ECalyxWeapon::Spear, Slot);
}

ECalyxWeapon WeaponFor(ECalAction Action)
{
	const uint8 Index = static_cast<uint8>(Action);
	if (Index >= static_cast<uint8>(ActionCount))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::WeaponFor: invalid ECalAction (%u); returning Spear"), static_cast<uint32>(Index));
		return ECalyxWeapon::Spear;
	}
	return GActionWeapons[Index];
}

ECalAction Primary(ECalyxWeapon Weapon)
{
	if (!CalyxRoster::Valid(Weapon))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Primary: invalid ECalyxWeapon (%u); returning None"), static_cast<uint32>(Weapon));
		return ECalAction::None;
	}
	return GPrimaryActions[static_cast<uint8>(Weapon)];
}

ECalAction Secondary(ECalyxWeapon Weapon)
{
	if (!CalyxRoster::Valid(Weapon))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::Secondary: invalid ECalyxWeapon (%u); returning None"), static_cast<uint32>(Weapon));
		return ECalAction::None;
	}
	return GSecondaryActions[static_cast<uint8>(Weapon)];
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

const FCalPacing& Pacing()
{
	return GPacing;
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

const FCalMaul& Maul()
{
	return GMaul;
}

const FCalPulse& Pulse()
{
	return GPulse;
}

const FCalMender& Mender()
{
	return GMender;
}

const FCalWeaponInfo& WeaponInfo(ECalyxWeapon Weapon)
{
	if (!CalyxRoster::Valid(Weapon))
	{
		UE_LOG(LogCalyx, Warning, TEXT("CalyxWeapons::WeaponInfo: invalid ECalyxWeapon (%u); returning empty info"), static_cast<uint32>(Weapon));
		return GInvalidWeaponInfo;
	}
	return GWeaponInfos[static_cast<uint8>(Weapon)];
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
	const float T = NormalizedAlphaT(DrawAlpha, GBow.Draw.MinTapDraw, TEXT("CalyxWeapons::EvalDrawDamage"));
	const float Raw = static_cast<float>(GBow.Draw.MinDamage)
		+ static_cast<float>(GBow.Draw.MaxDamage - GBow.Draw.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}

float EvalDrawSpeedCmPerSec(float DrawAlpha)
{
	const float T = NormalizedAlphaT(DrawAlpha, GBow.Draw.MinTapDraw, TEXT("CalyxWeapons::EvalDrawSpeedCmPerSec"));
	return GBow.Draw.MinSpeedCmPerSec + (GBow.Draw.MaxSpeedCmPerSec - GBow.Draw.MinSpeedCmPerSec) * T;
}

int32 EvalMaulSmashDamage(float ChargeAlpha)
{
	const float T = NormalizedAlphaT(ChargeAlpha, GMaul.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalMaulSmashDamage"));
	const float Raw = static_cast<float>(GMaul.Charge.MinDamage)
		+ static_cast<float>(GMaul.Charge.MaxDamage - GMaul.Charge.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}

int32 EvalPulseLobDamage(float ChargeAlpha)
{
	const float T = NormalizedAlphaT(ChargeAlpha, GPulse.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalPulseLobDamage"));
	const float Raw = static_cast<float>(GPulse.Charge.MinDamage)
		+ static_cast<float>(GPulse.Charge.MaxDamage - GPulse.Charge.MinDamage) * T;
	return FMath::RoundToInt(Raw);
}

float EvalPulseLobSpeedCmPerSec(float ChargeAlpha)
{
	const float T = NormalizedAlphaT(ChargeAlpha, GPulse.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalPulseLobSpeedCmPerSec"));
	return GPulse.Charge.MinSpeedCmPerSec + (GPulse.Charge.MaxSpeedCmPerSec - GPulse.Charge.MinSpeedCmPerSec) * T;
}

float EvalPulseLobRadiusCm(float ChargeAlpha)
{
	const float T = NormalizedAlphaT(ChargeAlpha, GPulse.Charge.MinTapCharge, TEXT("CalyxWeapons::EvalPulseLobRadiusCm"));
	return GPulse.Charge.MinRadiusCm + (GPulse.Charge.MaxRadiusCm - GPulse.Charge.MinRadiusCm) * T;
}
}
