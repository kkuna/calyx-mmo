#pragma once

#include "CoreMinimal.h"

class ACalyxController;

/**
 * Editor-only standalone desktop visual & interactive UI test for Part 6's character/wardrobe panel
 * (FCalyxProfilePanel). Drives the real Slate panel solely through UE PlayerController key events
 * and FSlateApplication events for the focused Create name box (no platform key injection, no
 * desktop automation, no guest network, no real profile DB).
 *
 * Activation flags (all required, NM_Standalone only):
 *   -RenderOffscreen -CalyxProfiles -CalyxProfileTest=<uniqueAlnum> -CalyxWardrobeShots=<dir>
 *
 * Exact root integration hook in CalyxWorld.cpp (1 hook, ordinary gameplay controls stay active):
 * 1. Add `#include "CalyxWardrobeCheck.h"` near the other `*Check.h` includes.
 * 2. Inside `ACalyxController::PreProcessInput(const float Dt, const bool bPaused)`, right after
 *    `if (!IsLocalController() || bPaused) return;`:
 *
 *      #if WITH_EDITOR
 *      if (CalyxWardrobeCheck::IsEnabled())
 *      {
 *          CalyxWardrobeCheck::Tick(*this, Dt);
 *          return;
 *      }
 *      #endif
 *
 * Do NOT add an early return in ACalyxController::PostProcessInput; FCalyxProfilePanel::HandleInput
 * and ordinary gameplay controls must stay active on every frame.
 */
namespace CalyxWardrobeCheck
{
#if WITH_EDITOR
	/** True when -RenderOffscreen, -CalyxProfiles, -CalyxProfileTest=<alnum>, and -CalyxWardrobeShots=<dir> are set. */
	bool IsEnabled();

	/** Ticked once per frame from ACalyxController::PreProcessInput while PostProcessInput remains active. */
	void Tick(ACalyxController& PC, float Dt);
#else
	inline bool IsEnabled() { return false; }
	inline void Tick(ACalyxController&, float) {}
#endif
}
