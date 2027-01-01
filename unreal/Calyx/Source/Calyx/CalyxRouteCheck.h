#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class ACalyxController;
class ACalyxCharacter;

/** A local regression route that uses the same capsule and inputs as normal play. */
struct FCalyxRouteCheck
{
	explicit FCalyxRouteCheck(const FString& Shots) : Directory(Shots) {}
	void Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt);
private:
	void Finish(bool bSuccess, const FString& Detail);
	FString Directory;
	int32 Stage = 0, Action = 0;
	float Wait = 0.f, TimeInStage = 0.f, Settled = 0.f;
	double Best = 1.e10;
	float Stuck = 0.f;
	bool bReady = false, bEnded = false;
};
#endif
