#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Editor-only local multiplayer integration harness for Part 6 Calyx local profiles.
 *
 * Isolation & command-line flags (all fixture logic compiles only under #if WITH_EDITOR):
 * - Shared flags on server and clients:
 *     -CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<uniqueAlphanumericID>
 *   Database is strictly isolated under FPaths::ProjectSavedDir()/ProfileTests/<Id>/Reach.sqlite
 *   (never touches the user's real profile DB and never accepts arbitrary file paths).
 * - Server:
 *     -CalyxProfileCheck=1  (Phase 1: creation, slot lock, duplicate name collision, public/private
 *                            replication, explicit non-combat ServerAward fixture + idempotent
 *                            duplicate grant-key check, preview/cancel, equip, coil socket,
 *                            authoritative sign-out + live relogin, distinct checkpoints/weapons,
 *                            clean checkpoint & graceful shutdown)
 *     -CalyxProfileCheck=2  (Phase 2: fresh server restart on same -CalyxProfileTest=<Id>,
 *                            ZERO ServerAward calls, verifies full SQLite persistence, launches
 *                            Late Observer on Slot 3, and verifies live wardrobe/style/weapon
 *                            replication + owner-only privacy)
 * - Clients (two supported modes):
 *   1. Separate processes:
 *        -CalyxProfileCheckRole=1|2|3 -CalyxProfilePhase=1|2
 *      Optional on Role 3 (Phase 2 Late Observer) only:
 *        -RenderOffscreen -ResX=1280 -ResY=720 -CalyxProfileShots=<dir>
 *   2. Grouped single headless process (--grouped in check_profiles.py, low commit footprint):
 *        -CalyxProfileGroup -CalyxProfilePhase=1|2 -nullrhi -game
 *      Uses HuntClientGroup independent worlds/connections on localhost: main world = Role 1,
 *      guest 1 = Role 2, and guest 2 = Role 3 (spawned late ONLY after the Phase 2
 *      ready_for_late_observer milestone via RequestHuntClientGroupExtra(2)).
 *
 * Existing hooks in CalyxWorld.cpp already cover both separate and grouped modes
 * (no additional CalyxWorld.cpp edits required):
 * 1. ACalyxGameMode::Tick(float Dt) inside #if WITH_EDITOR:
 *      CalyxProfileCheck::TickServer(GetWorld(), Dt);
 * 2. ACalyxController::PreProcessInput(const float Dt, const bool bPaused):
 *      if (CalyxProfileCheck::IsClientEnabled())
 *      {
 *          CalyxProfileCheck::TickClient(*this, Dt);
 *          return;
 *      }
 * 3. ACalyxController::PostProcessInput(const float Dt, const bool bPaused) inside #if WITH_EDITOR:
 *      if (... || CalyxProfileCheck::IsClientEnabled() || ...) return;
 */
namespace CalyxProfileCheck
{
#if WITH_EDITOR
	/** True when -CalyxProfileCheck=1 or 2 is passed on the server command line. */
	bool IsServerEnabled();

	/** True when -CalyxProfileCheckRole=1..3 or headless -CalyxProfileGroup is passed on the client command line. */
	bool IsClientEnabled();

	/** Ticked once per server frame from ACalyxGameMode::Tick(float Dt). */
	void TickServer(UWorld* World, float Dt);

	/** Ticked once per client frame from ACalyxController::PreProcessInput(float Dt, bool bGamePaused). */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsServerEnabled() { return false; }
	inline bool IsClientEnabled() { return false; }
	inline void TickServer(UWorld*, float) {}
	inline void TickClient(ACalyxController&, float) {}
#endif
}
