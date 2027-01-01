#pragma once

#include "CoreMinimal.h"

class ACalyxController;
class ACalyxPlayerState;
class SCalyxSocialOverlay;
class UGameViewportClient;
enum class ECalyxChatChannel : uint8;

/**
 * Controller-owned local Slate social panel for Calyx (desktop keyboard/mouse).
 *
 * Features:
 * - Chat composer (Enter) with /say and /party, plain/international text via SEditableTextBox,
 *   bounded 60-line mute-filtered history, private notices, and subtle fading feed in multiplayer.
 * - Players panel (P) with editable display name and party label, online/away roster, and
 *   per-guest-ID mute toggles.
 * - Deferred keyboard focus so WASD/gameplay never triggers while typing, cursor release/restore,
 *   Escape dismissal, Meta-menu suppression, and zero work in headless/dedicated/test-NPC windows.
 *
 * No world globals. Owned per ACalyxController via TSharedPtr<FCalyxSocialPanel>.
 */
struct FCalyxSocialPanel : public TSharedFromThis<FCalyxSocialPanel>
{
public:
	FCalyxSocialPanel();
	~FCalyxSocialPanel();

	FCalyxSocialPanel(const FCalyxSocialPanel&) = delete;
	FCalyxSocialPanel& operator=(const FCalyxSocialPanel&) = delete;

	/** Attach the Slate overlay to the owning local player's viewport. Call from ACalyxController::BeginPlay. */
	void Initialize(ACalyxController& Controller);

	/** Detach the Slate overlay and release focus/references cleanly. Call from ACalyxController::EndPlay. */
	void Shutdown();

	/**
	 * Call from ACalyxController::PostProcessInput after Fitting exclusion and before Escape-to-quit / gameplay controls.
	 * Pass bExternalMenuOpen = true whenever a Meta menu or modal overlay is active so social stays suppressed.
	 * Returns true when the social panel owns input for this frame (suppressing Escape-quit, Tab, WASD, look, attacks).
	 */
	bool HandleInput(ACalyxController& Controller, float DeltaTime, bool bExternalMenuOpen = false);

	/** Dismiss any open social panel. Pass bRestoreCursor = false when yielding to another menu that owns the cursor. */
	void Dismiss(bool bRestoreCursor = true);

	/** True while either the chat composer or the Players panel is open. */
	bool IsOpen() const { return bChatOpen || bPlayersOpen; }

	/** True when initialized for an interactive local viewport (false in headless/dedicated/test-NPC worlds). */
	bool IsActive() const { return bInitialized; }

private:
	friend class SCalyxSocialOverlay;

	bool ShouldEnableForController(const ACalyxController& Controller) const;
	bool TryAttachOverlay(ACalyxController& Controller);
	ACalyxPlayerState* ResolvePlayerState(const ACalyxController& Controller) const;
	bool IsMultiplayerSession(const ACalyxController& Controller) const;
	bool IsExternalSlateFocusBlocking() const;
	int32 ResolveSlateUserIndex(const ACalyxController& Controller) const;
	float ComputePanelScale(const ACalyxController& Controller) const;

	void OpenChat(ACalyxController& Controller);
	void OpenPlayers(ACalyxController& Controller);
	void CloseChat(ACalyxController& Controller, bool bRestoreCursor);
	void ClosePlayers(ACalyxController& Controller, bool bRestoreCursor);
	void CloseAll(ACalyxController& Controller, bool bRestoreCursor);

	void ApplyCursorOnOpen(ACalyxController& Controller);
	void RestoreCursorOnClose(ACalyxController& Controller, bool bForceLockGame = false);
	void ReturnFocusToGameViewport(ACalyxController& Controller);
	void MarkInputConsumedThisFrame();

	// Callbacks from SCalyxSocialOverlay
	void HandleChatCommitted(const FString& RawText, bool bOnEnter);
	void HandleChannelToggleClicked();
	void HandleProfileSubmitted(const FString& RequestedName, const FString& RequestedParty);
	void HandleLeavePartyClicked();
	void HandleMuteToggled(const FString& TargetGuestId);
	void HandleTogglePlayersFromUi();
	void HandleToggleChatFromUi();
	void HandleDismissFromUi();
	void HandleDismissNoticeFromUi();

	void SyncFromPlayerState(ACalyxController& Controller, double NowSeconds, bool bForceMessages, bool bForceRoster);

	TWeakObjectPtr<ACalyxController> OwnerController;
	TWeakObjectPtr<UGameViewportClient> AttachedViewport;
	TSharedPtr<SCalyxSocialOverlay> OverlayWidget;

	bool bInitialized = false;
	bool bChatOpen = false;
	bool bPlayersOpen = false;
	bool bCursorWasFreeBeforeOpen = false;
	bool bExternalSuppressed = false;
	bool bHasInitialChatSnapshot = false;
	bool bUserHasSentChat = false;

	ECalyxChatChannel ActiveChannel;
	uint64 LastConsumedFrame = 0;

	double LastMessagePollTime = -100.0;
	double LastRosterPollTime = -100.0;
	int32 LastObservedNoticeId = 0;
	int32 LastDismissedNoticeId = 0;
	double LastNoticeArrivalTime = -100.0;

	FString LastSyncedSelfName;
	FString LastSyncedSelfParty;
	bool bLastSyncedSelfAway = false;
};
