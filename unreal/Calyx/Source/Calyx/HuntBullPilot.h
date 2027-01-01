#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Editor-only local 20-player Foundry Alpha Bellow-Bull proof harness.
 *
 * Opt-in via `-HuntTest -HuntBull` (compiled out of Shipping / non-editor builds).
 * Reuses the existing one-process bundled-real-UE-client mechanism (HuntClientGroup)
 * and drives each client exclusively through normal ACalyxController::InputKey
 * inputs (WASD, MouseX/MouseY, Q, RMB, LMB, 1-4, Space, LeftShift) — zero cheats,
 * zero direct authority damage, zero shortcuts.
 */
namespace HuntBullPilot
{
#if WITH_EDITOR
	/** True when both -HuntTest and -HuntBull are present on the command line. */
	bool IsEnabled();

	/**
	 * Spreads seats 0..19 on a flat Foundry yard ring outside both the safe arrival
	 * alcove and the boss's 1050 cm auto-aggro radius, facing Boss Home (+500, 0).
	 */
	FTransform FoundryRingSpawnTransform(uint8 Seat);

	/** Spawns the single ABellowBull at Boss Home (+500, 0) yaw 180 in the Foundry yard. */
	void SpawnBoss(UWorld* World);

	/** Emits one-time authoritative server UNetDriver configuration (tick rate, PktLag, PktLoss). */
	void EmitServerNetConfig(UWorld* World);

	/** Emits current UNetDriver byte/packet/loss counters (called at ~1 Hz and on exit). */
	void EmitServerNetStats(UWorld* World, bool bFinal = false);

	/** Emits authoritative per-seat contribution tally from ABellowBull::ContributionOf. */
	void EmitServerTally(UWorld* World, bool bFinal = false);

	/** Authoritative ~10 Hz server snapshot (plus ~1 Hz net_stats and first-death bull_tally). */
	void SampleServer(UWorld* World, float Elapsed);

	/**
	 * Real-input client pilot called from ACalyxController::PreProcessInput once GoTime
	 * is active. Emits one-time client net_config and ~10 Hz + edge-triggered snapshots.
	 */
	void RunClient(ACalyxController* Controller, float Elapsed, float Dt);

	/**
	 * Returns true on the main client world (never on guest worlds) once boss defeat
	 * has been observed long enough for all 20 clients to record death and Down01 settle.
	 */
	bool ShouldMainClientExit(const ACalyxController* Controller, float Elapsed);
#else
	inline bool IsEnabled() { return false; }
	inline FTransform FoundryRingSpawnTransform(uint8) { return FTransform::Identity; }
	inline void SpawnBoss(UWorld*) {}
	inline void EmitServerNetConfig(UWorld*) {}
	inline void EmitServerNetStats(UWorld*, bool = false) {}
	inline void EmitServerTally(UWorld*, bool = false) {}
	inline void SampleServer(UWorld*, float) {}
	inline void RunClient(ACalyxController*, float, float) {}
	inline bool ShouldMainClientExit(const ACalyxController*, float) { return false; }
#endif
}
