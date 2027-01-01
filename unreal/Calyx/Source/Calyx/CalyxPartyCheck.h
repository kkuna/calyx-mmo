#pragma once

#include "CoreMinimal.h"

class ACalyxController;

/**
 * Reproducible three-client local desktop integration check for Part 5 private party invitations.
 *
 * Exercises real slash commands (ACalyxPlayerState::SubmitChatInput) and profile/party RPCs:
 * - Role 1 ("Sunreach Lead"): /invite with spaces, decline notice, case-insensitive re-invite +
 *   repeated-invite guard, private /party chat, invited-party persistence while teammate is away,
 *   founder /leave without stranding remaining teammates, and post-leave /party rejection.
 * - Role 2 ("Maren Vale"): owner-only pending invite accessors, /decline, /accept, private /party
 *   chat, brief disconnect + 12s reconnect inside invited party, non-founder ServerInvitePlayerByGuestId
 *   expansion to 3 members, post-founder-leave /party chat, and final /leave disband.
 * - Role 3 ("Kaelen Drift"): zero pending-invite leakage, manual open-tag same-label ("Private Party")
 *   bypass attempt verifying bidirectional /party isolation, accepting non-founder invite into 3-person
 *   party, surviving founder leave, and clean disband notice without stranding.
 *
 * Minimal ACalyxController hook (in ACalyxController::PreProcessInput, right after IsLocalController/bPaused):
 *   #if !UE_BUILD_SHIPPING
 *   if (CalyxPartyCheck::IsClientEnabled())
 *   {
 *       CalyxPartyCheck::TickClient(*this, Dt);
 *       return;
 *   }
 *   #endif
 */
namespace CalyxPartyCheck
{
#if !UE_BUILD_SHIPPING
	/** True when -CalyxPartyCheck=1, 2, or 3 is passed on the client command line. */
	bool IsClientEnabled();

	/** Single per-frame client test tick invoked from ACalyxController::PreProcessInput. */
	void TickClient(ACalyxController& PC, float Dt);
#else
	inline bool IsClientEnabled() { return false; }
	inline void TickClient(ACalyxController&, float) {}
#endif
}
