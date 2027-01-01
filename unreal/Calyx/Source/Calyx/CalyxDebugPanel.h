#pragma once

#include "CalyxDebugRegistry.h"

class SCalyxDebugOverlay;
class UGameViewportClient;

/** The menu on the owning client. Drawn from the registry: a new row needs nothing here. Owned by the player's debug component. */
class FCalyxDebugPanel
{
public:
	explicit FCalyxDebugPanel(UCalyxDebugComponent& InDebug);
	~FCalyxDebugPanel();

	/** True while the menu owns the keys. */
	bool HandleInput(ACalyxController& Player, float Dt, bool bOtherPanel);
	void Answered(FName Id, bool bOk, const FString& Text);

	bool IsOpen() const { return bOpen; }
	ECalDebugTab Tab() const { return Shown; }
	/** The row the keys work on. */
	FName Selected() const;
	/** What the row shows: what the player has dialled in, or else what the server holds. */
	float ShownValue(const FCalDebugAction& Row) const;
	const FString& Feedback() const { return Message; }
	bool FeedbackOk() const { return bMessageOk; }

private:
	friend class SCalyxDebugOverlay;

	struct FDraft
	{
		float Value = 0.f;
		double SendAt = 0;   // 0 once sent, or for a row that waits for its button
		double ForgetAt = 0; // when a sent value gives way to the server's
	};

	void Attach(ACalyxController& Player);
	void SetOpen(ACalyxController& Player, bool bNow);
	void SetTab(ECalDebugTab Now);
	void MoveFocus(int32 By);
	void Nudge(const FCalDebugAction& Row, int32 Steps);
	void SetDraft(const FCalDebugAction& Row, float Value);
	void Press(const FCalDebugAction& Row);
	void SendDrafts(bool bAll);
	void CopyPosition();
	void Say(bool bOk, const FString& Text);
	TArray<const FCalDebugAction*> RowsOf(ECalDebugTab Which) const;

	UCalyxDebugComponent& Debug;
	TSharedPtr<SCalyxDebugOverlay> Overlay;
	TWeakObjectPtr<UGameViewportClient> Viewport;
	TMap<FName, FDraft> Drafts;
	FString Message;
	bool bMessageOk = true;
	double MessageAt = -100;
	ECalDebugTab Shown = ECalDebugTab::Character;
	int32 Focus[int32(ECalDebugTab::Count)] = {};
	bool bOpen = false;
	bool bCursorWasFree = false;
	FKey Repeating;
	double RepeatAt = 0;
};
