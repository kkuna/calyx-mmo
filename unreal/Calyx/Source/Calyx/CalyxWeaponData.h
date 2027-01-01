#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponKind.h"
#include "CalyxWeaponData.generated.h"

/**
 * Stable combat action identifiers shared across all five weapon roles.
 * Native tuning tables are generated offline into CalyxWeaponData.cpp from Config/Weapons.json
 * via game/unreal/scripts/weapon_data.py (use --check to verify freshness).
 */
UENUM()
enum class ECalAction : uint8
{
	None = 0,
	Thrust1 = 1,
	Thrust2 = 2,
	Thrust3 = 3,
	Lunge = 4,
	Taunt = 5,
	Slam = 6,
	Dome = 7,
	Arrow = 8,
	Fire = 9,
	Frost = 10,
	Tear = 11,
	Volley = 12,
	MaulSwing = 13,
	MaulSmash = 14,
	Cleave = 15,
	Whirlwind = 16,
	Leap = 17,
	Overdrive = 18,
	PulseBolt = 19,
	PulseLob = 20,
	Blaze = 21,
	Tether = 22,
	Nova = 23,
	Beam = 24,
	MenderBolt = 25,
	HealBeam = 26,
	Circle = 27,
	Purge = 28,
	Mark = 29,
	Beacon = 30,
};

struct FCalPacing;

/** Global combat timing constants in native UE units (seconds, ticks). */
struct FCalTiming
{
	float TickSec = 0.0f;
	float InputBufferSec = 0.0f;
	float SwapDurationSec = 0.0f;
	float AutoHolsterSec = 0.0f;
	int32 RollIFrameTicks = 0;
	float RollIFrameSec = 0.0f;
};

/** Player fighter survivability and recovery rules. */
struct FCalFighter
{
	int32 MaxHp = 0;
	float RegenDelaySec = 0.0f;
	int32 RegenPerTick = 0;
	float RegenPerSec = 0.0f;
	float NonlethalRecoverySec = 0.0f;
	float HurtDurationSec = 0.0f;
};

/** Training target combat and recovery rules. */
struct FCalTarget
{
	int32 MaxHp = 0;
	float RespawnSec = 0.0f;
	float EngageTimeoutSec = 0.0f;
	float PulseCooldownSec = 0.0f;
	int32 PulseDamage = 0;
	float ExposedMultiplier = 1.0f;
	float QuietHealDelaySec = 0.0f;
	int32 DisengageHealPerTick = 0;
	float DisengageHealPerSec = 0.0f;
};

/** Kinetic shield guard rules for Arc-Spear. */
struct FCalGuard
{
	float RaiseSec = 0.0f;
	float DamageMultiplier = 1.0f;
	int32 BlockChargeGain = 0;
};

/** Spear/shield weapon metadata and non-move rules. */
struct FCalSpear
{
	const TCHAR* Name = TEXT("");
	const TCHAR* Role = TEXT("");
	float ComboResetSec = 0.0f;
	FCalGuard Guard;
};

/** Hunter Bow draw, release, and weakpoint rules (seconds, cm/s). */
struct FCalBowDraw
{
	float FullDrawSec = 0.0f;
	float MinTapDraw = 0.0f;
	int32 MinDamage = 0;
	int32 MaxDamage = 0;
	float MinSpeedCmPerSec = 0.0f;
	float MaxSpeedCmPerSec = 0.0f;
	float WeakMultiplier = 1.0f;
	float ZoomWeakMultiplier = 1.0f;
	float LooseDurationSec = 0.0f;
	float LooseRecoveryStartSec = 0.0f;
};

/** Hunter Bow metadata and draw rules. */
struct FCalBow
{
	const TCHAR* Name = TEXT("");
	const TCHAR* Role = TEXT("");
	FCalBowDraw Draw;
};

/** Charged overhead smash rules for Shock-Maul RMB (seconds). */
struct FCalMaulCharge
{
	float FullChargeSec = 0.0f;
	float MinTapCharge = 0.0f;
	int32 MinDamage = 0;
	int32 MaxDamage = 0;
};

/** Repeated-tick melee spin rules for Shock-Maul Whirlwind Surge. */
struct FCalMaulWhirlwind
{
	int32 TickDamage = 0;
	float TickIntervalSec = 0.0f;
	int32 TickCount = 0;
	float MoveSpeedMultiplier = 1.0f;
};

/** Leap slam travel and part-tear rules for Shock-Maul Breaker Leap (cm, cm/s). */
struct FCalMaulLeap
{
	float SpeedCmPerSec = 0.0f;
	float MaxDistanceCm = 0.0f;
	float ImpactRadiusCm = 0.0f;
	float PartTearMultiplier = 1.0f;
};

/** Self-buff burst rules for Shock-Maul Overdrive. */
struct FCalMaulOverdrive
{
	float DurationSec = 0.0f;
	float AttackSpeedMultiplier = 1.0f;
	int32 BonusShockDamage = 0;
	float ShockBuildupPerHit = 0.0f;
};

/** Shock-Maul metadata and bruiser tuning rules. */
struct FCalMaul
{
	const TCHAR* Name = TEXT("");
	const TCHAR* Role = TEXT("");
	FCalMaulCharge Charge;
	FCalMaulWhirlwind Whirlwind;
	FCalMaulLeap Leap;
	FCalMaulOverdrive Overdrive;
};

/** Charged elemental lob rules for Pulse Staff RMB (seconds, cm/s, cm). */
struct FCalPulseCharge
{
	float FullChargeSec = 0.0f;
	float MinTapCharge = 0.0f;
	int32 MinDamage = 0;
	int32 MaxDamage = 0;
	float MinSpeedCmPerSec = 0.0f;
	float MaxSpeedCmPerSec = 0.0f;
	float MinRadiusCm = 0.0f;
	float MaxRadiusCm = 0.0f;
};

/** Ground fire pool tick rules for Pulse Staff Blaze Bomb. */
struct FCalPulseBlaze
{
	int32 PoolTickDamage = 0;
	float PoolTickIntervalSec = 0.0f;
	int32 PoolTicks = 0;
	float FireBuildupPerTick = 0.0f;
};

/** Root, slow, and shock buildup rules for Pulse Staff Shock Tether. */
struct FCalPulseTether
{
	float RootSec = 0.0f;
	float SlowSec = 0.0f;
	float SlowMultiplier = 1.0f;
	float ShockBuildup = 0.0f;
};

/** Frost buildup rules for Pulse Staff Cryo Nova. */
struct FCalPulseNova
{
	float FrostBuildup = 0.0f;
};

/** Channeled piercing beam tick rules for Pulse Staff Overload Beam (seconds, cm). */
struct FCalPulseBeam
{
	int32 TickDamage = 0;
	float TickIntervalSec = 0.0f;
	int32 TickCount = 0;
	float RangeCm = 0.0f;
	float WidthCm = 0.0f;
	float ShockBuildupPerTick = 0.0f;
};

/** Pulse Staff metadata and control/AoE tuning rules. */
struct FCalPulse
{
	const TCHAR* Name = TEXT("");
	const TCHAR* Role = TEXT("");
	FCalPulseCharge Charge;
	FCalPulseBlaze Blaze;
	FCalPulseTether Tether;
	FCalPulseNova Nova;
	FCalPulseBeam Beam;
};

/** Held RMB targeted healing beam rules for Mender's Staff (seconds, cm, degrees). */
struct FCalMenderHealBeam
{
	int32 HealPerTick = 0;
	float TickIntervalSec = 0.0f;
	float RangeCm = 0.0f;
	float HalfAngleDeg = 0.0f;
	float ThreatPerHeal = 0.0f;
};

/** Deployable AoE healing zone rules for Mender's Staff Verdant Circle (seconds, cm). */
struct FCalMenderCircle
{
	int32 HealPerTick = 0;
	float TickIntervalSec = 0.0f;
	int32 TickCount = 0;
	float RangeCm = 0.0f;
	float RadiusCm = 0.0f;
	float DurationSec = 0.0f;
	float ThreatPerHeal = 0.0f;
};

/** Cleanse and instant AoE burst heal rules for Mender's Staff Purge Pulse (cm). */
struct FCalMenderPurge
{
	int32 BurstHeal = 0;
	float RadiusCm = 0.0f;
	float ThreatPerHeal = 0.0f;
};

/** Weakpoint amplification rules for Mender's Staff Hunter's Mark (cm, seconds). */
struct FCalMenderMark
{
	float RangeCm = 0.0f;
	float DurationSec = 0.0f;
	float PartyDamageMultiplier = 1.0f;
};

/** Long-range ally shield and revive boost rules for Mender's Staff Revive Beacon (cm, seconds). */
struct FCalMenderBeacon
{
	float RangeCm = 0.0f;
	float RadiusCm = 0.0f;
	float ShieldSec = 0.0f;
	float DurationSec = 0.0f;
	float ReviveSpeedMultiplier = 1.0f;
	int32 ReviveHealBonus = 0;
};

/** Mender's Staff metadata and support/healing tuning rules. */
struct FCalMender
{
	const TCHAR* Name = TEXT("");
	const TCHAR* Role = TEXT("");
	FCalMenderHealBeam HealBeam;
	FCalMenderCircle Circle;
	FCalMenderPurge Purge;
	FCalMenderMark Mark;
	FCalMenderBeacon Beacon;
};

/** Common weapon identity metadata for any ECalyxWeapon. */
struct FCalWeaponInfo
{
	ECalyxWeapon Weapon = ECalyxWeapon::Spear;
	const TCHAR* Name = TEXT("");
	const TCHAR* Role = TEXT("");
	ECalAction PrimaryAction = ECalAction::None;
	ECalAction SecondaryAction = ECalAction::None;
};

/** Per-arrow speed and angular spread offset for Volley Rain (cm/s, degrees). */
struct FCalVolleyShot
{
	float SpeedCmPerSec = 0.0f;
	float YawOffsetDeg = 0.0f;
	float PitchOffsetDeg = 0.0f;
};

/**
 * Immutable per-action tuning row in native UE units (cm, seconds, degrees, cm/s).
 * For Arrow, MaulSmash, and PulseLob, Damage/SpeedCmPerSec/RadiusCm store full-charge maxima;
 * use Draw()/Maul()/Pulse() or Eval* helpers for partial charge.
 * For repeated-tick attacks (Whirlwind, Beam), Damage stores per-tick damage; see Maul().Whirlwind / Pulse().Beam.
 * For Dome, Overdrive, Blaze, Tether, Circle, and Beacon, DurationSec is cast commit and FieldDurationSec is deployed lifetime.
 */
struct FCalMove
{
	ECalAction Action = ECalAction::None;
	const TCHAR* Name = TEXT("");
	bool bBow = false;
	int32 SkillSlot = -1;

	int32 Damage = 0;
	float CooldownSec = 0.0f;
	float WindupSec = 0.0f;
	float ActiveSec = 0.0f;
	float RecoveryStartSec = 0.0f;
	float RecoverySec = 0.0f;
	float DurationSec = 0.0f;
	float ChainSec = 0.0f;

	float ReachCm = 0.0f;
	float HalfAngleDeg = 0.0f;
	float RadiusCm = 0.0f;
	float SpeedCmPerSec = 0.0f;

	int32 ChargeGain = 0;
	int32 EmpoweredChargeCost = 0;
	int32 EmpoweredBonusDamage = 0;

	float ShieldSec = 0.0f;
	float FieldDurationSec = 0.0f;
	float ExposedSec = 0.0f;
	float StaggerDelaySec = 0.0f;
	float ChillDelaySec = 0.0f;

	int32 BurnDamage = 0;
	float BurnIntervalSec = 0.0f;
	int32 BurnTicks = 0;

	int32 BlastDamage = 0;
	float BlastDelaySec = 0.0f;

	int32 ProjectileCount = 0;
};

namespace CalyxWeapons
{
	inline constexpr int32 ActionCount = 31;
	inline constexpr int32 ComboCount = 3;
	inline constexpr int32 SkillSlotCount = 4;
	inline constexpr int32 VolleyShotCount = 3;
	inline constexpr int32 MaxCharge = 100;

	/** True if Action is within the defined ECalAction range [0, ActionCount). */
	bool IsValid(ECalAction Action);

	/** Safe lookup for any ECalAction. Flags invalid values with a warning and falls back to None. */
	const FCalMove& Get(ECalAction Action);

	/** Safe lookup for weapon skill slots 0..3 by weapon enum. Flags invalid inputs and returns None. */
	ECalAction Skill(ECalyxWeapon Weapon, int32 Slot);

	/** Legacy safe lookup for Spear (false) or Bow (true) skill slots 0..3. Flags invalid slots and returns None. */
	ECalAction Skill(bool bBow, int32 Slot);

	/** Owning weapon for any ECalAction (None maps to Spear). Flags invalid enum values and returns Spear. */
	ECalyxWeapon WeaponFor(ECalAction Action);

	/** Primary LMB action for a weapon (Spear->Thrust1, Bow->Arrow, Maul->MaulSwing, Pulse->PulseBolt, Mender->MenderBolt). */
	ECalAction Primary(ECalyxWeapon Weapon);

	/** Secondary RMB action for a weapon (Maul->MaulSmash, Pulse->PulseLob, Mender->HealBeam; Spear/Bow->None stances). */
	ECalAction Secondary(ECalyxWeapon Weapon);

	/** Safe lookup for spear combo steps 0..2. Flags invalid steps with a warning and returns None. */
	ECalAction ComboStep(int32 StepIndex);

	/** True strictly for Hunter Bow actions (Arrow, Fire, Frost, Tear, Volley). Flags invalid enum values and returns false. */
	bool IsBow(ECalAction Action);

	const FCalTiming& Timing();

	/** The pacing rules as the file has them. Combat reads CalyxPacing::Get, which a server may override while playing. */
	const FCalPacing& Pacing();

	const FCalFighter& Fighter();
	const FCalTarget& Target();
	const FCalSpear& Spear();
	const FCalBow& Bow();
	const FCalBowDraw& Draw();
	const FCalMaul& Maul();
	const FCalPulse& Pulse();
	const FCalMender& Mender();

	/** Common metadata lookup for any ECalyxWeapon. Flags invalid enum values and returns empty metadata. */
	const FCalWeaponInfo& WeaponInfo(ECalyxWeapon Weapon);

	/** Returns the 3 Volley Rain arrow specs (speed cm/s, yaw/pitch offsets deg). */
	TConstArrayView<FCalVolleyShot> VolleyShots();

	/** Safe lookup for Volley Rain arrow index 0..2. Flags invalid indices and returns a zeroed spec. */
	const FCalVolleyShot& VolleyShot(int32 Index);

	/** Evaluates bow loose damage for normalized draw [0..1] using MinTapDraw..1 scaling. Flags non-finite input. */
	int32 EvalDrawDamage(float DrawAlpha);

	/** Evaluates bow loose projectile speed (cm/s) for normalized draw [0..1]. Flags non-finite input. */
	float EvalDrawSpeedCmPerSec(float DrawAlpha);

	/** Evaluates Shock-Maul Smash damage for normalized charge [0..1] using MinTapCharge..1 scaling. Flags non-finite input. */
	int32 EvalMaulSmashDamage(float ChargeAlpha);

	/** Evaluates Pulse Staff Lob damage for normalized charge [0..1] using MinTapCharge..1 scaling. Flags non-finite input. */
	int32 EvalPulseLobDamage(float ChargeAlpha);

	/** Evaluates Pulse Staff Lob projectile speed (cm/s) for normalized charge [0..1]. Flags non-finite input. */
	float EvalPulseLobSpeedCmPerSec(float ChargeAlpha);

	/** Evaluates Pulse Staff Lob blast radius (cm) for normalized charge [0..1]. Flags non-finite input. */
	float EvalPulseLobRadiusCm(float ChargeAlpha);
}
