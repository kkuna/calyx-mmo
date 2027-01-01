#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class UWorld;

/**
 * Editor-only Part 8 camp armory roundtrip proof for a single isolated saved Seeker.
 *
 * Strictly compiled out of non-editor and Shipping builds (#if WITH_EDITOR) with zero new
 * player-facing RPCs. Opt-in requires ALL of:
 *   -CalyxArmoryCheck=1|2 -CalyxProfiles -CalyxLocalGuests -CalyxProfileTest=<validAlnumId>
 *
 * Phase 1 (-CalyxArmoryCheck=1):
 *   - Opens a pre-seeded authentic Part 6 v1 save in Slot 1, triggering automatic v1 -> v2
 *     migration (pre-v2 backup + 5-track weapon_mastery backfill) and enters Playing away from camp.
 *   - Proves standard denial of ServerSetWeaponSlot away from camp (no revision bump or issue).
 *   - Stages the Seeker at WeaverLoomPosition() on the server (controlled test staging only).
 *   - Exercises all 10 unordered weapon pairs across Spear, Bow, Maul, Pulse, Mender via normal
 *     ServerSetWeaponSlot RPCs, socketing a Focus Coil onto Shock-Maul via normal ServerSocket,
 *     proving one bound copy each, zero duplication on reissue, and retained item GUIDs + coils.
 *   - Proves Primary <-> Secondary slot swaps while holding Primary and while holding Secondary
 *     (after a genuine Q SwapWeapon()), preserving active slot & refreshing authority Weapon/Outfit.
 *   - Grants test mastery on Maul (Lv 2) and Mender (65 XP) via editor-only ServerSetMasteryForTest,
 *     verifies AllowsSkill/Stats + no-op reissue, signs out cleanly, and exits.
 *
 * Phase 2 (-CalyxArmoryCheck=2, launched in a separate fresh server world from the migrated v2 DB):
 *   - Re-opens Slot 1, enters Playing, confirms persisted Primary/Secondary pair, active Secondary
 *     slot (bSecondary -> Maul), all 5 weapon GUIDs + coils, all 5 mastery tracks, AllowsSkill/Stats,
 *     live Q-swap on the restored pair, and clean sign-out.
 */
namespace CalyxArmoryCheck
{
#if WITH_EDITOR
	/** True when -CalyxArmoryCheck=1|2 and isolated local profile flags are set on a dedicated server. */
	bool IsServerEnabled();

	/** True when -CalyxArmoryCheck=1|2 and isolated local profile flags are set on a client. */
	bool IsClientEnabled();

	/** Server-side controlled camp staging and Phase 1 editor-only mastery step. Call from ACalyxGameMode::Tick. */
	void TickServer(UWorld* World, float Dt);

	/** Single-client armory roundtrip driver. Call from ACalyxController::PreProcessInput. */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsServerEnabled() { return false; }
	inline bool IsClientEnabled() { return false; }
	inline void TickServer(UWorld*, float) {}
	inline void TickClient(ACalyxController&, float) {}
#endif
}
