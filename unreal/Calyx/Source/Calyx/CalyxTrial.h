#pragma once
#include "CoreMinimal.h"

// Development only: recorded clips on trial. A film lays them over the Seeker at their own speed, so that somebody can choose between them by
// watching. They live outside Content, take no part in combat, and nothing here exists in a Shipping build. See CalyxTrial.cpp.
#if !UE_BUILD_SHIPPING

#include "CalyxInertia.h"

class UAnimSequence;
struct FPoseContext;

/** What the film asks for in this frame. Written on the game thread. */
struct FCalTrialNow
{
	bool bOn = false;                    // a film with clips is running
	const UAnimSequence* Clip = nullptr; // null is her usual pose
	int32 Serial = 0;                    // another number for every clip that starts
	float Time = 0;                      // second of the clip
	float Legs = 1;                      // 1 the whole body comes from the clip, 0 her legs keep walking
	float HalfLife = 0.06f;              // how fast the rest of the pose before dies away
	FQuat Grip = FQuat::Identity;        // the spear in the frame of the right hand, as it was recorded
	FVector Face = FVector::ZeroVector, Top = FVector::ZeroVector; // the recorded shield in the frame of the left hand. Zero holds it as the game does
	bool bUp = false, bShield = false;   // weapon up, facing the view, and the shield unfolded
};

namespace CalyxTrial
{
	extern FCalTrialNow Now;
}

/** Lays the clip over a finished pose. Worker thread. */
struct FCalTrialPlayer
{
	void Lay(FPoseContext& Output, const FCalTrialNow& Now, float Dt);

private:
	FCalInertia Inertia;
	int32 Last = 0;
	float Held = 0;
	FQuat Grip = FQuat::Identity;
};

#endif
