#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Reproducible Part 5 local multiplayer combat verification for the Alpha Bellow-Bull.
 *
 * Isolation & flags (all fixture logic compiles only under #if WITH_EDITOR):
 * - Server: `-CalyxBullCheck -CalyxBullScenario=solo|group|wipe`
 *   plus `-CalyxLog=<dir>/server.jsonl`.
 *   Spawns (or binds to existing) ABellowBull at (+500, 0) yaw 180 in the circular flat foundry
 *   yard centered at (180000, 0, 0), monitors authoritative combat/scaling/soak/revive/wipe
 *   invariants on every server tick, and logs `BULLCHECK SERVER PASS` or `BULLCHECK SERVER FAIL`.
 * - Clients: `-CalyxBullCheckRole=1|2|3 -CalyxBullScenario=solo|group|wipe`
 *   Optional on Role 1 only: `-RenderOffscreen -ResX=1280 -ResY=720 -CalyxBullShots=<dir>`.
 *   Uses ONLY real player inputs (movement, dodge, weapon swap, bow draw/skills, spear combo/skills,
 *   and `F` revive via UHuntPlayerComponent::ServerInteract) — zero GM damage or shortcuts, and
 *   zero party-tag requirement.
 *
 * Binding hooks (mirror ReachMachineCheck in CalyxWorld.cpp):
 * 1. ACalyxGameMode::StartPlay():
 *      if (BullCheck::IsServerEnabled()) BullCheck::SpawnTestBoss(GetWorld());
 *    (Skip default Emerald Reach Hound/Dummy/wildlife when BullCheck::IsServerEnabled().)
 * 2. ACalyxGameMode::RestartPlayer(AController* C):
 *      When BullCheck::IsServerEnabled(), spawn the player in the safe arrival alcove at
 *      (-2240, 0) offset from (180000, 0, 0) facing east (yaw 0) — BullCheck::SafeAlcoveSpawnTransform(Seat)
 *      is provided as an optional convenience helper.
 * 3. ACalyxGameMode::Tick(float Dt):
 *      BullCheck::TickServer(GetWorld(), Dt);
 * 4. ACalyxController::PreProcessInput(float Dt, bool bGamePaused):
 *      if (BullCheck::IsClientEnabled()) { BullCheck::TickClient(*this, Dt); return; }
 */
namespace BullCheck
{
	enum class EScenario : uint8
	{
		None = 0,
		Solo = 1,
		Group = 2,
		Wipe = 3,
	};

#if WITH_EDITOR
	/** True when -CalyxBullCheck is passed on the server command line. */
	bool IsServerEnabled();

	/** True when -CalyxBullCheckRole=1..3 is passed on the client command line. */
	bool IsClientEnabled();

	/** Active scenario parsed from -CalyxBullScenario=solo|group|wipe (defaults to Solo when enabled). */
	EScenario ActiveScenario();

	/** Convenience safe-alcove spawn transform near (-2240, 0) offset facing east (yaw 0). */
	FTransform SafeAlcoveSpawnTransform(uint8 Seat);

	/**
	 * Idempotently locates or spawns the single ABellowBull at (+500, 0) yaw 180 in the foundry yard.
	 * Safe to call from ACalyxGameMode::StartPlay(); also called lazily on the first TickServer.
	 */
	void SpawnTestBoss(UWorld* World);

	/** Ticked once per server frame from ACalyxGameMode::Tick(float Dt). */
	void TickServer(UWorld* World, float Dt);

	/** Ticked once per client frame from ACalyxController::PreProcessInput(float Dt, bool bGamePaused). */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsServerEnabled() { return false; }
	inline bool IsClientEnabled() { return false; }
	inline EScenario ActiveScenario() { return EScenario::None; }
	inline FTransform SafeAlcoveSpawnTransform(uint8) { return FTransform::Identity; }
	inline void SpawnTestBoss(UWorld*) {}
	inline void TickServer(UWorld*, float) {}
	inline void TickClient(ACalyxController&, float) {}
#endif
}
