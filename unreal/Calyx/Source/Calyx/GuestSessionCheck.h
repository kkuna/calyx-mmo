#pragma once
#include "CoreMinimal.h"

#if WITH_EDITOR
class UCalyxGuestSession;

/** Three local connections, one deliberate leave and rejoin. Runs only in the guest check. */
struct FGuestSessionCheck
{
	explicit FGuestSessionCheck(int32 Number) : Role(Number), Started(FPlatformTime::Seconds()) {}
	void Step(UCalyxGuestSession& Session);
private:
	void Finish(bool bPassed, const TCHAR* Why);
	int32 Role;
	double Started;
	int32 Stage = 0;
	FString OriginalId;
	FString OriginalName;
	FString OtherId;
	FVector OriginalSpot = FVector::ZeroVector;
	uint8 Seat = 0;
	bool bSawAway = false;
	bool bSawReturn = false;
	double AwayAt = 0;
};
#endif
