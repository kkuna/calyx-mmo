#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Editor-only Part 8 co-op role verification harness for the Alpha Bellow-Bull encounter.
 *
 * Strictly compiled out of non-editor and Shipping builds (#if WITH_EDITOR), with zero new
 * player-facing RPCs. Opt-in via isolated local loopback flags:
 * - Server:
 *     -CalyxRoleCheck -CalyxRolePlayers=5 -CalyxProfiles -CalyxLocalGuests
 *     -CalyxProfileTest=<uniqueAlnum> -multihome=127.0.0.1 -port=<port>
 *     -CalyxLog=<out>/server.jsonl
 * - Client (headless multi-world group in one process via HuntClientGroup):
 *     -CalyxRoleGroup -CalyxRolePlayers=5 -CalyxRoleExtra=4 -nullrhi -CalyxProfiles
 *     -CalyxLocalGuests -CalyxProfileTest=<uniqueAlnum> -CalyxLog=<out>/client1.jsonl
 *   (Supports 5 roles by default covering all 5 weapon archetypes, or -CalyxRolePlayers=4
 *   -CalyxRoleExtra=3 for the dependable 4-role core victory path. Optional standalone
 *   single-role fallback: -CalyxRoleCheckRole=1..5.)
 *
 * Verifies Docs/04 Part 8 end-to-end across isolated local save slots (1..5):
 * - Role 1 (Slot 1, Vanguard): Arc-Spear + Kinetic Shield (default starter pair, Kinetic Guard,
 *   Pulse Taunt, Shock Lunge, Arc Slam, Aegis Dome, sustained boss aggro, turning Cone sweeps
 *   away from the party).
 * - Role 2 (Slot 2, Bruiser): Shock-Maul paired via real camp armory ServerSetWeaponSlot,
 *   executing all 4 Maul abilities (Rending Cleave, Whirlwind Surge multi-tick, Breaker Leap,
 *   Overdrive) plus MaulSwing / charged MaulSmash.
 * - Role 3 (Slot 3, Ranger): Hunter Bow (genuine Q swap from starter Spear -> Bow, zoomed
 *   weakpoint & Hunter's Mark-boosted shots, Fire/Frost/Tear/Volley).
 * - Role 4 (Slot 4, Mender): Mender's Staff paired via real camp armory ServerSetWeaponSlot,
 *   deploying Verdant Circle (real HP restored), cleansing Burn via Purge Pulse, channeling
 *   Heal Beam, casting Revive Beacon (timed shield), applying Hunter's Mark (zero free damage,
 *   replicated MarkedFor across all allies), and generating modest healing threat without
 *   stealing tank aggro.
 * - Role 5 (Slot 5, Caster, when RolePlayers == 5): Pulse Staff paired via real camp armory
 *   ServerSetWeaponSlot, executing all 4 Pulse abilities via real authoritative events
 *   (Blaze Bomb + ground pool ticks, Shock Tether, Cryo Nova, Overload Beam multi-tick) plus
 *   PulseBolt / charged PulseLob.
 *
 * Controlled isolated test-only setup:
 * - Places newly entered Seekers at WeaverLoomPosition() for real AtCamp() armory calls.
 * - Unlocks Mastery Lv 2 via editor-only UCalyxProfileComponent::ServerSetMasteryForTest.
 * - Stages all playing Seekers around Foundry Boss Home before setting GameState->GoTime.
 * - Only the actual fight can injure or ignite a player. A missed Burn or Purge fails this check.
 * - All gameplay movement, aiming, guards, attacks, skills, Q swaps, and post-kill F salvage
 *   claims run exclusively through genuine ACalyxController::InputKey -> PostProcessInput.
 */
namespace CalyxRoleCheck
{
#if WITH_EDITOR
	/** True when -CalyxRoleCheck is passed on the server command line. */
	bool IsServerEnabled();

	/** True when -CalyxRoleGroup (with -nullrhi) or -CalyxRoleCheckRole=1..5 is passed on a client. */
	bool IsClientEnabled();

	/** Configured role count (4 or 5; defaults to 5 via -CalyxRolePlayers=4|5). */
	int32 ActiveRoleCount();

	/**
	 * Idempotently spawns or binds the single ABellowBull at Boss Home (+500, 0) yaw 180 in the
	 * Foundry yard. Call from ACalyxGameMode::StartPlay() (skipping default Reach wildlife).
	 */
	void SpawnTestBoss(UWorld* World);

	/** Authoritative server coordinator and invariant monitor. Call from ACalyxGameMode::Tick. */
	void TickServer(UWorld* World, float Dt);

	/**
	 * Real-input client pilot. Call from ACalyxController::PreProcessInput and return from
	 * PreProcessInput (do NOT skip ACalyxController::PostProcessInput so injected InputKey
	 * events run through the genuine player input pipeline).
	 */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsServerEnabled() { return false; }
	inline bool IsClientEnabled() { return false; }
	inline int32 ActiveRoleCount() { return 5; }
	inline void SpawnTestBoss(UWorld*) {}
	inline void TickServer(UWorld*, float) {}
	inline void TickClient(ACalyxController&, float) {}
#endif
}
