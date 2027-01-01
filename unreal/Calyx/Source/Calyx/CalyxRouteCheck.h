#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class ACalyxController;
class ACalyxCharacter;

/** A local regression route that uses the same capsule and inputs as normal play. */
struct FCalyxRouteCheck
{
	explicit FCalyxRouteCheck(const FString& Shots, bool bInFoundry = false, bool bInCamp = false)
		: Directory(Shots)
		, bFoundry(bInFoundry)
		, bCamp(bInCamp)
	{
	}

	void Step(ACalyxController& PC, ACalyxCharacter& Player, float Dt);

private:
	enum class EFoundryStep : uint8
	{
		None = 0,
		WaitEnterReady,
		WaitEnterArrive,
		WaitBullAndPhoto,
		WalkToReturnDial,
		WaitLeaveReady,
		WaitLeaveArrive,
		Done,
	};

	void StepFoundry(ACalyxController& PC, ACalyxCharacter& Player, float Dt);
	void Finish(bool bSuccess, const FString& Detail);

	FString Directory;
	bool bFoundry = false, bCamp = false;
	EFoundryStep FoundryStep = EFoundryStep::None;
	int32 Stage = 0, Action = 0;
	float Wait = 0.f, TimeInStage = 0.f, Settled = 0.f, FoundryElapsed = 0.f;
	double Best = 1.e10;
	float Stuck = 0.f;
	bool bReady = false, bEnded = false, bSawBull = false;
};
#endif
