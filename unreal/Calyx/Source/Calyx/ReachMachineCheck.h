#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Reproducible two-client local multiplayer Part 4 integration check for Fanear and Sower.
 *
 * Isolation & flags (all fixture logic compiles only under #if WITH_EDITOR):
 * - Server: `-CalyxMachineCheck` (optional `SpawnTestMachines` from ACalyxGameMode::StartPlay,
 *   per-tick authoritative verification from ACalyxGameMode::Tick, and `-CalyxLog=server.jsonl`
 *   telemetry flushed on completion).
 * - Clients: `-CalyxMachineCheckRole=1` (primary hunter, optional `-RenderOffscreen` +
 *   `-CalyxMachineShots=<dir>` capturing 6 gameplay/HUD shots including intact side-view Fanear
 *   focus windup) and `-CalyxMachineCheckRole=2` (late-joining scout launched after Client 1
 *   breaks a Fanear fan and verifies Close Lunge without Focused Pulse).
 *
 * Binding hooks:
 * - ACalyxGameMode::StartPlay(): skip default Hound/Dummy/wildlife when
 *   ReachMachineCheck::IsServerEnabled(), and optionally call SpawnTestMachines(GetWorld()).
 * - ACalyxGameMode::Tick(float Dt): call ReachMachineCheck::TickServer(GetWorld(), Dt).
 * - ACalyxController::PreProcessInput(float Dt, bool bGamePaused): if
 *   ReachMachineCheck::IsClientEnabled(), call ReachMachineCheck::TickClient(*this, Dt) and return.
 */
namespace ReachMachineCheck
{
#if WITH_EDITOR
	/** True when -CalyxMachineCheck is passed on the server command line. */
	bool IsServerEnabled();

	/** True when -CalyxMachineCheckRole=1 or 2 is passed on the client command line. */
	bool IsClientEnabled();

	/**
	 * Idempotently spawns the isolated test Fanear and Sower on the central clearing using
	 * SpawnActorDeferred<AReachMachine> / Configure(Kind) / FinishSpawning before play.
	 * Safe to call from ACalyxGameMode::StartPlay(); also called lazily on the first TickServer.
	 */
	void SpawnTestMachines(UWorld* World);

	/** Ticked once per server frame from ACalyxGameMode::Tick(float Dt). */
	void TickServer(UWorld* World, float Dt);

	/** Ticked once per client frame from ACalyxController::PreProcessInput(float Dt, bool bGamePaused). */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsServerEnabled() { return false; }
	inline bool IsClientEnabled() { return false; }
	inline void SpawnTestMachines(UWorld*) {}
	inline void TickServer(UWorld*, float) {}
	inline void TickClient(ACalyxController&, float) {}
#endif
}
