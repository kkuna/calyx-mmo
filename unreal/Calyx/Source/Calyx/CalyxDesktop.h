#pragma once
#include "CoreMinimal.h"
#include "CalyxPreferences.h"
#include "CalyxScreen.h"

class ACalyxController;

// Single owner for desktop menus and focus, created only on a rendered client.
class FCalyxDesktop
{
public:
	FCalyxDesktop();
	~FCalyxDesktop();
	void Initialize(ACalyxController& PC);
	void Shutdown();
	// Pass bOtherPanel for chat, creation, styling or fitting. Focus loss always wins.
	bool HandleInput(ACalyxController& PC, float Dt, bool bOtherPanel);
	bool IsOpen() const;
	bool IsSuspended() const;
	void Open();
	void ActivationChanged(bool bActive);
	FCalPreferences Prefs;
	struct FImpl;
private:
	TUniquePtr<FImpl> Impl;
};
