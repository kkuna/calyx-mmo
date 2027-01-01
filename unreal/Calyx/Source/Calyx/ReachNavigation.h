#pragma once

#include "CoreMinimal.h"

class AActor;
class ANavMeshBoundsVolume;
class UWorld;
struct FHitResult;

/**
 * Shared server-authoritative navigation layer for Emerald Reach machines (Part 4+).
 * Uses UE 5.9 NavigationSystem + Recast with runtime authority-only bounds, late-solid inclusion,
 * swept static clearance for wider beasts (up to 110 cm radius), and real-surface ground seating.
 */
namespace ReachNavigation
{
/** Default Recast agent radius (cm) matching DefaultEngine.ini SupportedAgents[0]. */
constexpr float DefaultAgentRadiusCm = 52.f;

/** Upper bound for swept obstacle clearance on wider beasts (Bellow-Bull, Alpha variants, etc.). */
constexpr float MaxSupportedBeastRadiusCm = 110.f;

/** Default walkable step rise (cm); matches DefaultEngine.ini and exceeds 32 cm valley stairs. */
constexpr float DefaultStepHeightCm = 36.f;

/** Minimum surface normal Z treated as walkable ground (~46.3 deg, matches CalyxFooting). */
constexpr float MaxWalkableNormalZ = 0.69f;

/** Default repath throttle interval and goal delta for cheap multi-machine steering. */
constexpr float DefaultRepathIntervalSec = 0.30f;
constexpr float DefaultGoalRepathThresholdCm = 90.f;

/** Bounds padding beyond the walkable edge and vertical valley envelope (cm). The western flanks climb to about 2200. */
constexpr float DefaultBoundsPadXYCm = 350.f;
constexpr float DefaultBoundsMinZCm = -500.f;
constexpr float DefaultBoundsMaxZCm = 2700.f;

/** Default valley navigation bounds: ReachTraversal::Rim round the line WestReach.h draws from the hunting ground to the depot. */
FBox DefaultValleyBounds();
/** Whether navigation built in this process has to go round something solid here. Further out the saved tiles already do, so only the bake needs it. */
bool NeedsSolidAt(const FVector& At);

/** Sphere-sweep center height above ground that clears 44.5 deg slopes and 36 cm steps while catching obstacles. */
float ComputeSweepCenterZ(float RadiusCm);

/** Maximum walkable vertical step/slope delta (cm) permitted in a single horizontal step. */
float ComputeMaxStepDeltaZ(float HorizontalStepCm);

/** True on standalone and server game worlds; false on remote clients and editor preview worlds. */
bool IsAuthorityNavWorld(const UWorld* World);

/**
 * Ensures a valid non-zero ANavMeshBoundsVolume exists on authority (reusing any placed volume).
 * Safe to call during UReachTraversalComponent::InitializeComponent (before NavigationSystem init)
 * or during BeginPlay (after NavigationSystem init). No-op on remote clients.
 */
ANavMeshBoundsVolume* EnsureBoundsVolume(UWorld* World, const FBox& Bounds = DefaultValleyBounds());

/**
 * Call on authority after late BeginPlay solids (WeaverWorkshop, Reedbinder, etc.) are registered.
 * Flushes pending octree updates and releases InitialLock so one clean Recast build covers all solids.
 */
void NotifyLateSolidsAndBuild(UWorld* World);

/** Marks all primitive components on Actor as non-nav-affecting so movable pawns/machines never dirty Recast tiles. */
void DisableNavigationOnActor(AActor& Actor);

/** True on authority once Recast navmesh has active built tiles and no pending initial/dirty build tasks. */
bool IsReady(const UWorld* World);

/**
 * Vertical static-world ground trace matching CalyxFooting's ECC_WorldStatic-only filter.
 * Rejects penetrating hits and unwalkable slopes (ImpactNormal.Z < MaxWalkableNormalZ).
 */
bool SampleAuthoritativeGround(
	const UWorld& World,
	const FVector& NearPoint,
	float SearchUpCm,
	float SearchDownCm,
	const AActor* IgnoreActor,
	FVector& OutGroundPoint,
	FVector* OutNormal = nullptr);

/** Projects Point onto Recast navmesh and seats Z onto the authoritative static ground surface. */
bool ProjectToGround(
	const UWorld& World,
	const FVector& Point,
	FVector& OutGroundPoint,
	const AActor* IgnoreActor = nullptr,
	float SearchRadiusCm = 150.f);

/** Sweeps a slope-safe static-only sphere of RadiusCm between two ground points; false if blocked by a wall/obstacle. */
bool IsSweepClear(
	const UWorld& World,
	const FVector& FromGround,
	const FVector& ToGround,
	float RadiusCm,
	const AActor* IgnoreActor,
	FHitResult* OutHit = nullptr);

/** True iff both Recast navmesh raycast and static swept clearance for RadiusCm are unobstructed. */
bool HasClearNavSegment(
	const UWorld& World,
	const FVector& Start,
	const FVector& End,
	float RadiusCm = DefaultAgentRadiusCm,
	const AActor* IgnoreActor = nullptr);

/**
 * Computes a ground-seated Recast waypoint path from Start to Goal into OutWaypoints (reusing buffer capacity).
 * Nudges interior corners outward from walls when AgentRadiusCm exceeds the navmesh's base AgentRadius.
 * Returns false when navmesh is not ready or no path exists (never fabricates a direct-through-wall path).
 */
bool FindGroundPath(
	const UWorld& World,
	const FVector& Start,
	const FVector& Goal,
	TArray<FVector>& OutWaypoints,
	float AgentRadiusCm = DefaultAgentRadiusCm,
	const AActor* Querier = nullptr,
	bool* bOutPartial = nullptr);

/** Picks a reachable random navmesh point within RadiusCm of Origin and seats it on authoritative ground. */
bool FindRandomReachablePoint(
	const UWorld& World,
	const FVector& Origin,
	float RadiusCm,
	FVector& OutGroundPoint,
	const AActor* IgnoreActor = nullptr);

/** True when -CalyxNavCheck was passed on the command line. */
bool IsDiagnosticEnabled();

/**
 * Opt-in server diagnostic ticked from ACalyxGameMode::Tick when -CalyxNavCheck is present.
 * Waits for navmesh readiness, runs projection/routing/clearance probes around real obstacles and slopes,
 * and logs a single NAVCHECK PASS/FAIL summary under LogCalyx.
 */
void TickDiagnostic(UWorld* World, float Dt);
}

/**
 * Lean, non-UObject per-machine path follower for server-authoritative sloped outdoor locomotion.
 * Reuses waypoint storage across repaths (zero per-frame allocations) and leaves actor rotation,
 * collision settings, and axes strictly to the caller.
 */
struct FReachPath
{
	/**
	 * Steps Machine along a Recast NavMesh path toward Goal at Speed (cm/s) over Dt (s),
	 * stopping within StopDistance (cm) and enforcing swept static clearance for Radius (cm).
	 * Returns true iff Machine moved; returns false if already within StopDistance, navmesh is not ready,
	 * or path/sweep is blocked. Never falls back to direct-through-wall movement.
	 */
	bool Step(AActor& Machine, const FVector& Goal, float Speed, float Dt, float StopDistance, float Radius);

	/** Clears cached waypoints and repath timers (call on disengage, stagger, teleport, or respawn). */
	void Reset();

	bool HasPath() const { return WaypointIndex < Waypoints.Num(); }
	bool IsBlocked() const { return bBlocked; }
	const FVector& GetLastMoveDirection() const { return LastMoveDir; }
	const TArray<FVector>& GetWaypoints() const { return Waypoints; }
	int32 GetCurrentWaypointIndex() const { return WaypointIndex; }

	/** Repath throttling defaults tuned for 6+ concurrent valley machines on a 60 Hz server. */
	float RepathIntervalSec = ReachNavigation::DefaultRepathIntervalSec;
	float GoalRepathThresholdCm = ReachNavigation::DefaultGoalRepathThresholdCm;

	// ---- Pure helpers exposed for deterministic automation tests ----
	static int32 AdvanceWaypointIndex(
		const FVector& CurrentPos,
		const TArray<FVector>& Points,
		int32 CurrentIndex,
		float AcceptanceRadiusCm);

	static bool ComputeWallSlideDirection(
		const FVector& DesiredDir2D,
		const FVector& HitNormal,
		FVector& OutSlideDir2D);

	static bool ShouldRepath(
		double NowSec,
		double NextRepathSec,
		bool bHasValidPath,
		bool bHasCachedGoal,
		const FVector& CachedGoal,
		const FVector& NewGoal,
		float GoalThresholdCm);

private:
	TArray<FVector> Waypoints;
	int32 WaypointIndex = 0;
	FVector CachedGoal = FVector::ZeroVector;
	FVector LastMoveDir = FVector::ZeroVector;
	double NextRepathTime = -1.0;
	float BlockedTime = 0.f;
	bool bHasCachedGoal = false;
	bool bBlocked = false;
};
