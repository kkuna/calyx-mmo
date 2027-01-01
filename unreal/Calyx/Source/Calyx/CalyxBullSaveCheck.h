#pragma once

#include "CoreMinimal.h"

class ACalyxCharacter;
class ACalyxController;
class UWorld;

/**
 * Editor-only multi-player persistent-profile Foundry Alpha Bellow-Bull test helper.
 *
 * Opt-in via `-HuntTest -HuntBull -CalyxBullSaveCheck -CalyxProfiles -CalyxLocalGuests
 * -CalyxProfileTest=<uniqueAlnum>` (compiled out of Shipping / non-editor builds).
 *
 * Scope:
 * - Zero production save path changes; relies on UCalyxProfileWorldSubsystem's existing
 *   -CalyxProfileTest=<uniqueAlnum> isolation under Calyx/Saved/ProfileTests/<id>/Reach.sqlite.
 * - Each connected client seat (0..19) independently opens local slot (Seat + 1) and creates
 *   (or enters) its own unique character through real UCalyxProfileComponent RPCs
 *   (ServerOpen -> ServerCreate / ServerEnter) until reaching ECalProfileStep::Playing.
 * - Once all RequiredPlayers are Playing and ready, the server places every playing Seeker
 *   in HuntBullPilot::FoundryRingSpawnTransform(Seat) with reliable movement/orientation reset
 *   before GoTime starts, then hands off seamlessly to the existing real-input HuntBullPilot.
 * - Emits owner-side profile_ready and profile_progress telemetry (including wire-level
 *   COND_OwnerOnly leak verification across remote pawns) for offline cross-checking against
 *   the SQLite database after all processes close.
 */
namespace CalyxBullSaveCheck
{
#if WITH_EDITOR
	/** True when -HuntTest, -HuntBull, and -CalyxBullSaveCheck are all present on the command line. */
	bool IsEnabled();

	/** Deterministic clean alphabetic character name for Seat 0..19 (passes CalyxGear::CheckName). */
	const TCHAR* HeroNameForSeat(int32 Seat);

	/**
	 * Drives per-seat profile onboarding (ServerOpen -> ServerCreate/ServerEnter -> Playing)
	 * while GoTime == 0. Returns true once this local controller's pawn is Playing with a valid
	 * committed profile (Revision >= 1) and is ready to call ServerReady().
	 */
	bool TickClientPreGo(ACalyxController& PC, float Dt);

	/**
	 * Server-side barrier: returns true once at least RequiredPlayers valid pawns exist in World
	 * and every one of them has Profile->Playing() with a unique LocalSlot in 1..20.
	 */
	bool AreAllProfilesPlaying(const UWorld* World, int32 RequiredPlayers);

	/**
	 * Server-side test-only setup called AFTER all profiles are Playing and BEFORE GoTime starts:
	 * places each playing Seeker at HuntBullPilot::FoundryRingSpawnTransform(Seat), resets
	 * combat/sprint/aim/jump/movement velocity, sets MOVE_Walking, and pushes controller rotation.
	 */
	void StagePlayingSeekersInFoundry(UWorld* World);

	/**
	 * Emits owner-replicated FCalProgress and remote COND_OwnerOnly privacy audit from a local
	 * client world (called once claim/award commits and replicates to the owning client).
	 */
	void EmitClientProfileProgress(const UWorld* World, const ACalyxCharacter* Me, const TCHAR* StageTag);
#else
	inline bool IsEnabled() { return false; }
	inline const TCHAR* HeroNameForSeat(int32) { return TEXT(""); }
	inline bool TickClientPreGo(ACalyxController&, float) { return false; }
	inline bool AreAllProfilesPlaying(const UWorld*, int32) { return true; }
	inline void StagePlayingSeekersInFoundry(UWorld*) {}
	inline void EmitClientProfileProgress(const UWorld*, const ACalyxCharacter*, const TCHAR*) {}
#endif
}
