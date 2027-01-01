#pragma once

#include "CoreMinimal.h"

struct FCalScreen
{
	// 0 = windowed, 1 = borderless, 2 = exclusive
	int32 Mode = 0;
	int32 Quality = 2; // Low, Medium, High, Epic
	FIntPoint Resolution = FIntPoint(1280,720);
	// Frames a second: a number, 0 for no limit, or FollowDisplay.
	static constexpr int32 FollowDisplay = -1;
	int32 FrameCap = 0;

	static FCalScreen Current();
	static TArray<FIntPoint> Choices();
	// Apply temporarily. During offscreen checks, avoid changing any OS or player settings.
	bool TryApply(FString& Error) const;
	void Confirm() const;
	void Revert() const;
	static bool Simulated();
	// Three under the desktop's refresh rate, or 0 when the platform cannot say.
	static int32 DisplayCap();
	// VSync already holds the screen's rate, so no second limit is set beside it.
	static bool VSync();
};
