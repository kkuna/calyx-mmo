#pragma once
#include "CoreMinimal.h"

struct FPoseContext;

/**
 * Carries the swing of the body from one clip into the next. What is left of the old pose, and of its speed, dies away on top of the new one.
 * One entry for each bone. See movement.md.
 */
struct FCalInertia
{
	/** Before the first call and after Forget nothing is carried over. */
	void Forget() { Last.Reset(); }
	/** bNew: Output comes from another clip than last time. Earlier fills in that clip a few hundredths of a second before, as many as it is told. */
	void Apply(FPoseContext& Output, bool bNew, float HalfLife, float Dt, TFunctionRef<void(FPoseContext&, double)> Earlier);

private:
	TArray<FVector> Off, OffV;
	FVector HipOff = FVector::ZeroVector, HipOffV = FVector::ZeroVector;
	TArray<FQuat> Last, Before;
	FVector LastHip = FVector::ZeroVector, BeforeHip = FVector::ZeroVector;
	float LastDt = 0;
};
