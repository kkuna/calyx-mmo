#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Templates/Function.h"

/**
 * Pure, engine-lightweight Redrock Foundry downed/revive rules, timing queries,
 * and safe-alcove spawn selection. Independent of UWorld and UObject so both
 * UHuntPlayerComponent and headless automation tests execute identical logic.
 */
enum class ECalRescueBlockReason : uint8
{
	None = 0,
	Self,
	OutsideFoundry,
	RescuerDowned,
	RescuerDisconnectedOrAway,
	RescuerAlreadyRescuing,
	RescuerDodging,
	RescuerInCombat,
	TargetNotDowned,
	TargetDisconnectedOrAway,
	TargetAlreadyBeingRevived,
	OutOfRange,
	NoLineOfSight,
};

enum class ECalDownedStepOutcome : uint8
{
	None = 0,
	StayDowned,
	CancelReviveOnly,
	CompleteRevive,
	ExpireSafeRespawn,
	LeftFoundryFallbackRespawn,
};

/** Pure snapshot of a player's replicated rescue timestamps and flags. */
struct FCalRescueTiming
{
	bool bDowned = false;
	double DownStartTime = -1000.0;
	double DownEndTime = -1000.0;
	bool bReviveActive = false;
	double ReviveStartTime = -1000.0;
	double ReviveEndTime = -1000.0;
};

/** Pure snapshot of start/continue eligibility checks for a rescuer -> downed pair. */
struct FCalRescuerEligibility
{
	bool bSameActor = false;
	bool bRescuerInFoundry = false;
	bool bTargetInFoundry = false;
	bool bRescuerAlive = false;
	bool bRescuerConnected = false;
	bool bRescuerAway = false;
	bool bRescuerAlreadyRescuing = false;
	bool bRescuerDodging = false;
	bool bRescuerInCombat = false;
	bool bTargetDowned = false;
	bool bTargetConnected = false;
	bool bTargetAway = false;
	bool bTargetAlreadyBeingRevived = false;
	bool bInRange = false;
	bool bHasLineOfSight = false;
};

namespace CalyxRescue
{
	inline const FVector FoundryCenter = FVector(180000.0, 0.0, 0.0);
	inline constexpr float FoundryRadiusCm = 2900.0f;
	inline constexpr float FoundryFloorZ = 0.0f;
	inline constexpr float FoundryVerticalMarginCm = 1600.0f;
	inline const FVector2D FoundryAlcoveOffset = FVector2D(-2240.0, 0.0);

	inline constexpr float DefaultCapsuleRadiusCm = 38.0f;
	inline constexpr float DefaultCapsuleHalfHeightCm = 92.0f;
	inline constexpr float SpawnFloorClearanceCm = 3.0f;
	inline constexpr float FoundrySpawnWallMarginCm = 42.0f;
	inline constexpr float SpawnPawnClearanceCm = 24.0f;

	inline constexpr float DownedDurationSec = 20.0f;
	inline constexpr float WipeDownedDurationSec = 4.0f;
	inline constexpr float ReviveChannelDurationSec = 3.0f;
	inline constexpr float ReviveRangeCm = 240.0f;
	inline constexpr float ReviveMaxVerticalDeltaCm = 160.0f;
	inline constexpr float ReviveTickIntervalSec = 0.1f;

	inline constexpr float RevivedHpFraction = 0.45f; // 45% (within 40-50%)
	inline constexpr float RevivedInvulnSec = 3.0f;

	inline constexpr double InactiveTime = -1000.0;
	inline constexpr double TimeEpsilon = 1e-4;

	/** World-space center of the Foundry ally safe spawn alcove at floor z=0. */
	FVector FoundryAlcoveCenter();

	/** True when XY lies within the Foundry radius (2900 cm) of FoundryCenter. */
	bool IsInFoundry2D(const FVector2D& XY);

	/** True when Location lies within the Foundry arena cylinder (radius 2900 cm, floor z=0). */
	bool IsInFoundry(const FVector& Location);

	/** Maximum safe distance from FoundryCenter so a pawn capsule never crosses radius 2900 cm. */
	float MaxSpawnRadiusFromCenter(float CapsuleRadiusCm = DefaultCapsuleRadiusCm);

	/** True when XY keeps the full pawn capsule strictly inside Foundry radius 2900 cm. */
	bool IsInsideFoundrySpawnDisk(const FVector2D& XY, float CapsuleRadiusCm = DefaultCapsuleRadiusCm);

	/** Clamps XY into the safe Foundry spawn disk so a capsule never crosses radius 2900 cm. */
	FVector2D ClampToFoundrySpawnDisk(const FVector2D& XY, float CapsuleRadiusCm = DefaultCapsuleRadiusCm);

	/** True when rescuer and downed ally are within 2.4 m horizontally and within vertical tolerance. */
	bool IsInReviveRange(const FVector& RescuerLocation, const FVector& DownedLocation);

	/** Flat yaw facing inward toward FoundryCenter from FromLocation. */
	FRotator FacingFoundryCenter(const FVector& FromLocation);

	/** Revived HP (45% of MaxHp, clamped to [1, MaxHp]). */
	int32 ComputeRevivedHp(int32 MaxHp);

	/** Builds deterministic, seat-ordered Foundry alcove spawn candidates strictly inside radius 2900 cm. */
	void BuildFoundrySafeSpawnCandidates(uint8 Seat, float CapsuleRadiusCm, TArray<FVector2D>& OutCandidates);

	/**
	 * Selects the first non-overlapping, collision-free Foundry safe spawn XY for Seat.
	 * Pass 1 enforces both pawn separation and IsWorldClear; Pass 2 relaxes only pawn separation
	 * if every slot is crowded; final fallback returns the seat's clamped alcove slot.
	 */
	FVector2D SelectFoundrySafeSpawn2D(
		uint8 Seat,
		float CapsuleRadiusCm,
		TConstArrayView<FVector2D> OccupiedPawns,
		TFunctionRef<bool(const FVector2D&)> IsWorldClear);

	/** True when another Foundry player can still revive downed allies. */
	bool IsViableFoundryAlly(bool bSameActor, bool bInFoundry, bool bAlive, bool bConnected, bool bAway);

	/** Validates whether a standing player may start a new revive channel on a downed target. */
	ECalRescueBlockReason ValidateStartRevive(const FCalRescuerEligibility& Check);

	/** Validates whether an already-paired rescuer -> downed channel may continue on the current tick. */
	ECalRescueBlockReason ValidateContinueRevive(const FCalRescuerEligibility& Check);

	/** Short telemetry/log token for a block/cancel reason. */
	const TCHAR* BlockReasonName(ECalRescueBlockReason Reason);

	/**
	 * Accelerates DownEndTime to at most Now + 4s when no viable Foundry ally exists.
	 * Never extends an already-shorter remaining downed window.
	 */
	bool ComputeAcceleratedDownEnd(
		bool bDowned,
		double CurrentDownEnd,
		double Now,
		bool bHasViableAllyInFoundry,
		double& OutNewDownEnd);

	/** Evaluates one authority step for a downed player at synced server time Now. */
	ECalDownedStepOutcome EvaluateDownedStep(
		const FCalRescueTiming& State,
		double Now,
		bool bOwnerInFoundry,
		bool bHasRescuer,
		ECalRescueBlockReason ReviveMaintainResult,
		bool bHasViableAllyInFoundry,
		double& InOutDownEndTime,
		bool& bOutDownEndChanged);

	// ---- Synced server clock presentation queries (authority, owner, and remote clients) ----

	float DownDurationSeconds(bool bDowned, double DownStart, double DownEnd);
	float DownSecondsLeft(bool bDowned, double DownEnd, double Now);
	float DownProgress01(bool bDowned, double DownStart, double DownEnd, double Now);
	float ReviveProgress01(bool bHasActiveRevive, double ReviveStart, double ReviveEnd, double Now);
	float ReviveSecondsLeft(bool bHasActiveRevive, double ReviveEnd, double Now);
}
