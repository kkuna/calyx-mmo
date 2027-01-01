#pragma once

#include "CoreMinimal.h"

struct FCalScreen
{
	// 0 = windowed, 1 = borderless, 2 = exclusive
	int32 Mode = 0;
	int32 Quality = 2; // Low, Medium, High, Epic
	FIntPoint Resolution = FIntPoint(1280,720);

	static FCalScreen Current();
	static TArray<FIntPoint> Choices();
	// Apply temporarily. During offscreen checks, avoid changing any OS or player settings.
	bool TryApply(FString& Error) const;
	void Confirm() const;
	void Revert() const;
	static bool Simulated();
};
