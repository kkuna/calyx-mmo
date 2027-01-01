#pragma once

#include "CoreMinimal.h"
#include "CalyxWeaponData.h"
#include "CalyxElements.generated.h"

/** Immediate reaction flags returned by FCalElements::Apply on the server. */
struct FCalElementResult
{
	bool bAppliedBuildup = false;
	bool bFrostTriggered = false;
	bool bShockTriggered = false;
	bool bShockCellInstant = false;
	bool bFireTriggered = false;
	bool bFuseLit = false;
	float StunDurationSec = 0.0f;
};

/**
 * Replicated authoritative elemental buildup, active status timers, and one-shot fuel fuse state.
 * Mutates only on Apply / TryConsumeFuelExplosion / Reset (zero per-tick net traffic).
 * Buildup decay is evaluated lazily against synced server time Now.
 */
USTRUCT()
struct FCalElements
{
	GENERATED_BODY()

	UPROPERTY()
	float Frost = 0.0f;

	UPROPERTY()
	float Shock = 0.0f;

	UPROPERTY()
	float Fire = 0.0f;

	UPROPERTY()
	double FrostLastHitAt = -1000.0;

	UPROPERTY()
	double ShockLastHitAt = -1000.0;

	UPROPERTY()
	double FireLastHitAt = -1000.0;

	UPROPERTY()
	double FrostUntil = 0.0;

	UPROPERTY()
	double ShockUntil = 0.0;

	UPROPERTY()
	double FireUntil = 0.0;

	UPROPERTY()
	double FuelDetonateAt = 0.0;

	UPROPERTY()
	bool bFuelFuseActive = false;

	UPROPERTY()
	bool bFuelConsumed = false;

	/**
	 * Server-authoritative elemental hit entry point.
	 * - Frost Arrow: accrues Frost (scaled by FrostScale, default 1.0f) -> 8s Brittle (+50% weapon damage).
	 * - Shock Lunge & empowered Arc Slam (bEmpowered=true): accrues Shock -> 3.5s stun; bShockCell triggers instant stun.
	 * - Fire Arrow: accrues Fire buildup (existing burn DoT code handles burn ticks; no double DoTs); bFuel lights 2s fuse once.
	 * BuildupScale weakens every meter against a machine above the player's level. At 0 the hit leaves no status at all.
	 */
	FCalElementResult Apply(ECalAction Skill, double Now, bool bShockCell = false, bool bFuel = false, bool bEmpowered = false, float FrostScale = 1.0f, float BuildupScale = 1.0f);

	/** Server-only one-shot fuel detonation check. Returns true once when Now >= FuelDetonateAt and marks consumed. */
	bool TryConsumeFuelExplosion(double Now);

	/** Clears all buildup, active statuses, and fuel fuse/consumed state for encounter respawn/reset. */
	void Reset();

	bool IsBrittle(double Now) const;
	bool IsShocked(double Now) const;
	bool IsBurning(double Now) const;
	bool IsFuelFuseLit(double Now) const;
	bool IsFuelReadyToDetonate(double Now) const;
	bool IsFuelConsumed() const { return bFuelConsumed; }

	/** Normalized [0..1] buildup after lazy decay at synced server time Now. */
	float FrostBuildup01(double Now) const;
	float ShockBuildup01(double Now) const;
	float FireBuildup01(double Now) const;

	float FrostRemainingSec(double Now) const;
	float ShockRemainingSec(double Now) const;
	float FireRemainingSec(double Now) const;
	float FuelFuseRemainingSec(double Now) const;

	/** Returns 1.5f while Brittle is active at Now, otherwise 1.0f. */
	float DamageMultiplier(double Now) const;
};
