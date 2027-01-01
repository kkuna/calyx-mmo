#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponData.generated.h"

/**
 * Stable combat action identifiers shared across spear/shield and bow tuning.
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
};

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

/** Per-arrow speed and angular spread offset for Volley Rain (cm/s, degrees). */
struct FCalVolleyShot
{
	float SpeedCmPerSec = 0.0f;
	float YawOffsetDeg = 0.0f;
	float PitchOffsetDeg = 0.0f;
};

/**
 * Immutable per-action tuning row in native UE units (cm, seconds, degrees, cm/s).
 * For Arrow, Damage and SpeedCmPerSec store full-draw maxima; use Draw() or EvalDraw* for partial draw.
 * For Dome, DurationSec is the cast commit duration and FieldDurationSec is the deployed dome lifetime.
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
	inline constexpr int32 ActionCount = 13;
	inline constexpr int32 ComboCount = 3;
	inline constexpr int32 SkillSlotCount = 4;
	inline constexpr int32 VolleyShotCount = 3;
	inline constexpr int32 MaxCharge = 100;

	/** True if Action is within the defined ECalAction range [0, ActionCount). */
	bool IsValid(ECalAction Action);

	/** Safe lookup for any ECalAction. Flags invalid values with a warning and falls back to None. */
	const FCalMove& Get(ECalAction Action);

	/** Safe lookup for weapon skill slots 0..3. Flags invalid slots with a warning and returns None. */
	ECalAction Skill(bool bBow, int32 Slot);

	/** Safe lookup for spear combo steps 0..2. Flags invalid steps with a warning and returns None. */
	ECalAction ComboStep(int32 StepIndex);

	/** True for bow actions (Arrow, Fire, Frost, Tear, Volley). Flags invalid enum values and returns false. */
	bool IsBow(ECalAction Action);

	const FCalTiming& Timing();
	const FCalFighter& Fighter();
	const FCalTarget& Target();
	const FCalSpear& Spear();
	const FCalBow& Bow();
	const FCalBowDraw& Draw();

	/** Returns the 3 Volley Rain arrow specs (speed cm/s, yaw/pitch offsets deg). */
	TConstArrayView<FCalVolleyShot> VolleyShots();

	/** Safe lookup for Volley Rain arrow index 0..2. Flags invalid indices and returns a zeroed spec. */
	const FCalVolleyShot& VolleyShot(int32 Index);

	/** Evaluates bow loose damage for normalized draw [0..1] using MinTapDraw..1 scaling. Flags non-finite input. */
	int32 EvalDrawDamage(float DrawAlpha);

	/** Evaluates bow loose projectile speed (cm/s) for normalized draw [0..1]. Flags non-finite input. */
	float EvalDrawSpeedCmPerSec(float DrawAlpha);
}
