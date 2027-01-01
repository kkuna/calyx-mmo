#pragma once

#include "CoreMinimal.h"

class ACalyxController;

/**
 * Independent editor-only live combat + persistence proof for Part 6 Calyx local profiles.
 *
 * Uses ONLY real player inputs (movement, over-shoulder aim, weapon swap, Bow skills/draw,
 * dodge, F interact, ServerEquip, ServerSignOut/Open/Enter) on an unmodified loopback server
 * launched with -CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<uniqueAlphanumericID>.
 * Zero server-side fixtures, zero teleports, zero stat/HP/damage/grant cheats.
 *
 * Command-line flags (compiled only under #if WITH_EDITOR):
 * - Phase 1: -CalyxHuntSaveCheck=1
 *     Creates Slot 1 ("Sora Briar"), swaps to Bow, fights and kills the real Reach Scrap-Hound,
 *     loots via F (verifying salvage, XP, BowXP > 0, SpearXP == 0, Shards, HoundMantle in bag),
 *     presses duplicate F beside the corpse (verifying zero double-grant), waits out of combat,
 *     equips HoundMantle via ServerEquip (verifying inventory, Worn().Back == 2, derived Stats),
 *     verifies live logout/relogin persistence, and signs out cleanly.
 * - Phase 2: -CalyxHuntSaveCheck=2 (fresh dedicated server on the same -CalyxProfileTest=<id>)
 *     Re-opens Slot 1 into Ready, verifies full persisted progress/equipment across restart,
 *     enters Playing, verifies Worn()/Weapon/Salvage/Stats (and optional rendered mantle check),
 *     and signs out cleanly.
 *
 * Exact hooks for integration owner in CalyxWorld.cpp (no TickServer hook needed):
 * 1. Include "CalyxHuntSaveCheck.h".
 * 2. ACalyxController::PreProcessInput(const float Dt, const bool bPaused):
 *      if (CalyxHuntSaveCheck::IsClientEnabled())
 *      {
 *          CalyxHuntSaveCheck::TickClient(*this, Dt);
 *          return;
 *      }
 * 3. ACalyxController::PostProcessInput(const float Dt, const bool bPaused) inside #if WITH_EDITOR:
 *      if (BullCheck::IsClientEnabled() || ReachMachineCheck::IsClientEnabled()
 *          || CalyxPartyCheck::IsClientEnabled() || CalyxProfileCheck::IsClientEnabled()
 *          || CalyxHuntSaveCheck::IsClientEnabled()) return;
 */
namespace CalyxHuntSaveCheck
{
#if WITH_EDITOR
	/** True when -CalyxHuntSaveCheck=1 or 2 is passed on the client command line. */
	bool IsClientEnabled();

	/** Ticked once per client frame from ACalyxController::PreProcessInput(float Dt, bool bGamePaused). */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsClientEnabled() { return false; }
	inline void TickClient(ACalyxController&, float) {}
#endif
}
