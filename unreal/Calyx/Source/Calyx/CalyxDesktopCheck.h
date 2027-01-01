#pragma once

#include "CoreMinimal.h"

class ACalyxController;

/**
 * Editor-only standalone desktop visual & interactive test for Part 7 desktop UX, focus handling,
 * Escape menu, chat suppression, isolated preferences save/load, live controller keybind rebinding,
 * and simulated display/quality rollback (no real display switch, no real user INI, no system audio).
 *
 * Activation flags (all required, NM_Standalone standard guest session only):
 *   -RenderOffscreen -CalyxDesktopTest=<uniqueAlnum> -CalyxDesktopShots=<dir>
 *
 * Exact root integration hook in CalyxWorld.cpp (1 hook, ordinary gameplay controls stay active):
 * 1. Add `#include "CalyxDesktopCheck.h"` near the other `*Check.h` includes.
 * 2. Inside `ACalyxController::PreProcessInput(const float Dt, const bool bPaused)`, right after
 *    `if (!IsLocalController() || bPaused) return;` (beside `CalyxWardrobeCheck::IsEnabled()`):
 *
 *      if (CalyxDesktopCheck::IsEnabled())
 *      {
 *          CalyxDesktopCheck::Tick(*this, Dt);
 *          return;
 *      }
 *
 * Do NOT add an early return in ACalyxController::PostProcessInput; `Desktop->HandleInput`,
 * `SocialPanel->HandleInput`, and ordinary gameplay controls must stay active on every frame.
 */
namespace CalyxDesktopCheck
{
#if WITH_EDITOR
	/** True when -RenderOffscreen, -CalyxDesktopTest=<alnum>, and -CalyxDesktopShots=<dir> are set. */
	bool IsEnabled();

	/** Ticked once per frame from ACalyxController::PreProcessInput while PostProcessInput remains active. */
	void Tick(ACalyxController& PC, float Dt);
#else
	inline bool IsEnabled() { return false; }
	inline void Tick(ACalyxController&, float) {}
#endif
}
