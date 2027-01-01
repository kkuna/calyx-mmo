#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Templates/Function.h"
#include "CalyxRescue.h"

/**
 * Pure, engine-lightweight authority passage rules between Emerald Reach (old relay ring terrace)
 * and Redrock Foundry (public same-server shared encounter yard).
 *
 * Uses shared geometry matching EmeraldReach.cpp / RelayLandmark.cpp and CalyxRescue.h so
 * dedicated servers, listen servers, clients, HUD prompts, and headless automation tests agree
 * with zero reliance on client-only relay beacons.
 */
enum class ECalPassageBlockReason : uint8
{
	None = 0,
	DeadOrDowned,
	Rescuing,
	DisconnectedOrAway,
	Cooldown,
	NotGrounded,
	Dodging,
	InCombat,
	FittingActive,
	WrongZone,
	OutOfRange,
	WrongHeight,
	EngagedInFoundry,
};

/** Pure snapshot of a player's state for Enter/Leave Foundry eligibility checks. */
struct FCalPassageCheck
{
	FVector Location = FVector::ZeroVector;
	double FeetZ = 0.0;
	double Now = 0.0;
	double LastPassageTime = CalyxRescue::InactiveTime;
	double FoundryEngagedUntil = CalyxRescue::InactiveTime;
	bool bAlive = false;
	bool bDowned = false;
	bool bRescuing = false;
	bool bConnected = false;
	bool bAway = false;
	bool bGrounded = false;
	bool bDodging = false;
	bool bInCombat = false;
	bool bFittingActive = false;
};

namespace CalyxPassage
{
	// Matches Reach::RelaySite / RelayLandmark::Site & Reach::Rim in EmeraldReach.cpp.
	inline const FVector ReachRelaySite = FVector(3900.0, 430.0, 120.0);
	inline constexpr float ReachRelayYawDeg = 198.0f;
	inline constexpr float ReachRimCm = 4850.0f;
	inline constexpr float ReachReturnRimMarginCm = 60.0f;

	// Relay plinth slab geometry matching ReachSolids() in EmeraldReach.cpp.
	inline constexpr float PlinthLowerRadiusCm = 454.0f;
	inline constexpr float PlinthMiddleRadiusCm = 412.0f;
	inline constexpr float PlinthUpperRadiusCm = 324.0f;
	inline constexpr float PlinthLowerTopZ = 120.0f;
	inline constexpr float PlinthMiddleTopZ = 140.0f;
	inline constexpr float PlinthUpperTopZ = 172.0f;

	// Emerald Reach -> Foundry outbound interaction bounds around the old ring plinth.
	// Route terrace waypoint (3515, 365) sits at r = 390.5 cm, FeetZ = 140 cm -> comfortably inside.
	inline constexpr float ReachOutboundRangeCm = 500.0f;
	inline constexpr float ReachOutboundMinFeetZ = 85.0f;
	inline constexpr float ReachOutboundMaxFeetZ = 280.0f;

	// Foundry -> Emerald Reach return interaction bounds in the rear west safe alcove.
	// Arrival around (-2240, 0) sits 460 cm east (every arrival seat is >= 325 cm away -> no bounce-back).
	inline const FVector2D FoundryReturnOffset = FVector2D(-2700.0, 0.0);
	inline constexpr float FoundryReturnRangeCm = 250.0f;
	inline constexpr float FoundryReturnMinFeetZ = -40.0f;
	inline constexpr float FoundryReturnMaxFeetZ = 180.0f;

	// Anti-chaining cooldown, post-passage accidental mantle-toggle settle, and Foundry combat quiet window.
	inline constexpr float PassageCooldownSec = 1.5f;
	inline constexpr float PostPassageMantleGraceSec = 0.4f;
	inline constexpr float FoundryCombatQuietSec = 3.0f;
	inline constexpr float ArrivalViewPitchDeg = -6.0f;

	// Emerald Reach clearing focal point so returning players face cleanly down the terrace into the valley.
	inline const FVector ReachClearingFocus = FVector(300.0, 0.0, 0.0);

	/** Converts Relay plinth local (LX toward hunter, LY to hunter's left, LZ above 120) to world space. */
	FVector RelayLocalToWorld(double LocalX, double LocalY, double LocalZ = 0.0);

	/** Safe walkable outbound marker spot on the open front deck of the old ring plinth. */
	FVector ReachOutboundMarkerLocation();

	/** World-space return interaction anchor inside the Foundry safe alcove: FoundryCenter + (-2700, 0, 0). */
	FVector FoundryReturnAnchor();

	/** True when Location/FeetZ is on the playable Emerald Reach relay plinth/terrace within outbound range. */
	bool IsInReachOutboundZone(const FVector& Location, double FeetZ);

	/** True when Location/FeetZ is inside the Foundry safe alcove return zone near (-2700, 0). */
	bool IsInFoundryReturnZone(const FVector& Location, double FeetZ);

	/** True when XY stays strictly within the playable Emerald Reach valley rim for a capsule of CapsuleRadiusCm. */
	bool IsInsideReachPlayableRim(const FVector2D& XY, float CapsuleRadiusCm = CalyxRescue::DefaultCapsuleRadiusCm);

	/**
	 * Expected plinth surface Z for an XY on the relay plinth slabs, or FallbackTerrainZ off-plinth.
	 * Matches the static plinth slabs authored in ReachSolids() (EmeraldReach.cpp).
	 */
	double ExpectedReachReturnSurfaceZ(const FVector2D& XY, double FallbackTerrainZ = 0.0);

	/** Flat yaw facing outward from FromLocation toward the Emerald Reach clearing. */
	FRotator FacingReachClearing(const FVector& FromLocation);

	/** Builds deterministic, seat-ordered return landing spots on the open front terrace/plinth deck. */
	void BuildReachReturnCandidates(uint8 Seat, float CapsuleRadiusCm, TArray<FVector2D>& OutCandidates);

	/**
	 * Selects the first non-overlapping, collision-free Emerald Reach return XY for Seat.
	 * Pass 1 enforces pawn separation + IsWorldClear; Pass 2 relaxes pawn separation;
	 * fallback returns the seat's primary terrace candidate.
	 */
	FVector2D SelectReachReturnSpawn2D(
		uint8 Seat,
		float CapsuleRadiusCm,
		TConstArrayView<FVector2D> OccupiedPawns,
		TFunctionRef<bool(const FVector2D&)> IsWorldClear);

	/** Validates Emerald Reach -> Foundry passage eligibility. */
	ECalPassageBlockReason ValidateEnterFoundry(const FCalPassageCheck& Check);

	/** Validates Foundry -> Emerald Reach passage eligibility (requires safe alcove retreat + not engaged). */
	ECalPassageBlockReason ValidateLeaveFoundry(const FCalPassageCheck& Check);

	/** True during the brief post-passage grace window that suppresses accidental double-F mantle toggles. */
	bool IsInPostPassageMantleGrace(double LastPassageTime, double Now);

	/** Short telemetry/log token for a passage block reason. */
	const TCHAR* BlockReasonName(ECalPassageBlockReason Reason);
}
