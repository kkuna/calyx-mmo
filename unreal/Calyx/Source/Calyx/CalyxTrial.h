#pragma once
#include "CoreMinimal.h"

// Development only: recorded clips on trial. A film lays them over the Seeker at their own speed, so that somebody can choose between them by
// watching. They live outside Content, take no part in combat, and nothing here exists in a Shipping build. See CalyxTrial.cpp.
#if !UE_BUILD_SHIPPING

#include "CalyxKit.h"

/** What the film asks for in this frame. Written on the game thread. */
struct FCalTrialNow : FCalBlowNow
{
	bool bOn = false;                    // a film with clips is running
	FVector Face = FVector::ZeroVector, Top = FVector::ZeroVector; // the recorded shield in the frame of the left hand. Zero holds it as the game does
	FVector ShieldSize = FVector::OneVector; // thickness, width and height against the shield as it was built
	bool bWorn = false;                  // the shield carried open along the forearm
	bool bUp = false, bShield = false;   // weapon up, facing the view, and the shield unfolded
};

namespace CalyxTrial
{
	extern FCalTrialNow Now;
}

#endif
