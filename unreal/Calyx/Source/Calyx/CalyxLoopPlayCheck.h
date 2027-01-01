#pragma once

#include "CoreMinimal.h"

class ACalyxController;

/**
 * Editor-only offscreen end-to-end desktop play-loop test (Part 7 repeatability & soak).
 *
 * Runs inside ONE private NM_Standalone offscreen editor client (-game -RenderOffscreen)
 * using isolated profile SQLite (-CalyxProfileTest=<id>) and isolated desktop preferences
 * (-CalyxDesktopTest=<id>). Never touches OS display/audio settings, real user saves, or
 * real Preferences.ini.
 *
 * Activation flags (all required except optional -CalyxLoopPlayShots and -CalyxLoopPlaySeconds):
 *   -RenderOffscreen -CalyxProfiles -CalyxLoopPlay
 *   -CalyxProfileTest=<uniqueAlnum> -CalyxDesktopTest=<uniqueAlnum>
 *   [-CalyxLoopPlayShots=<dir>] [-CalyxLoopPlaySeconds=<float>]
 *
 * Exact root integration hook in CalyxWorld.cpp (1 hook, ordinary gameplay controls stay active):
 * 1. Add `#include "CalyxLoopPlayCheck.h"` beside `#include "CalyxDesktopCheck.h"`.
 * 2. Inside `ACalyxController::PreProcessInput(const float Dt, const bool bPaused)`, right after
 *    `if (ActionMap) ActionMap->BeginFrame(*this, Desktop ? &Desktop->Prefs : nullptr);`
 *    (beside `CalyxDesktopCheck::IsEnabled()` / `CalyxWardrobeCheck::IsEnabled()`):
 *
 *      if (CalyxLoopPlayCheck::IsEnabled())
 *      {
 *          CalyxLoopPlayCheck::Tick(*this, Dt);
 *          return;
 *      }
 *
 * Do NOT add an early return in ACalyxController::PostProcessInput; `Desktop->HandleInput`,
 * `ProfilePanel->HandleInput`, `SocialPanel->HandleInput`, `ActionMap`, and ordinary gameplay
 * controls must stay active on every frame.
 *
 * Synthetic / offscreen boundaries (labeled explicitly in logs):
 * - Display mode switches (F11 / Alt+Enter / Exclusive) and all 4 graphics quality presets
 *   drive the real FCalyxDesktop UI & 15s confirmation modal over FCalScreen::Simulated() == true.
 * - Focus loss uses synthetic Desktop->ActivationChanged(false/true) while movement keys are held;
 *   launched with -nosound so audio suspension is verified at CalyxPrefs::Suspended(World).
 * - Sign-out invokes Profile->ServerSignOut() (same RPC as the Character Sheet Sign Out button).
 */
namespace CalyxLoopPlayCheck
{
#if WITH_EDITOR
	/** True when -RenderOffscreen, -CalyxProfiles, -CalyxLoopPlay, and valid isolated IDs are set. */
	bool IsEnabled();

	/** Ticked once per frame from ACalyxController::PreProcessInput while PostProcessInput remains active. */
	void Tick(ACalyxController& PC, float Dt);
#else
	inline bool IsEnabled() { return false; }
	inline void Tick(ACalyxController&, float) {}
#endif
}
