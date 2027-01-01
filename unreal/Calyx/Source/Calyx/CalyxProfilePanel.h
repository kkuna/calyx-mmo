#pragma once

#include "CoreMinimal.h"

class ACalyxController;
struct FMinimalViewInfo;

// Local desktop interaction layer, one instance per human controller.
class FCalyxProfilePanel
{
public:
	FCalyxProfilePanel();
	~FCalyxProfilePanel();
	void Initialize(ACalyxController& PC);
	void Shutdown();
	bool IsOpen() const;
	bool HandleInput(ACalyxController& PC, float Dt, bool bOtherPanelOpen);
	bool PreviewCamera(FMinimalViewInfo& Camera) const;
	struct FImpl;
private:
	TUniquePtr<FImpl> Impl;
};
