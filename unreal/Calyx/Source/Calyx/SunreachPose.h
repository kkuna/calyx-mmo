#pragma once
#include "CoreMinimal.h"
#include "CalyxAnim.h"
#include "SunreachPose.generated.h"

/** What a visitor tells its pose, gathered on the game thread once per frame. World space, real size. */
struct FSunreachAsk
{
	bool bSmith = false;
	uint8 Build = 1;        // as in FCalLook
	double Clock = 0;       // the server's, smoothed
	FVector Velocity = FVector::ZeroVector;
	float Yaw = 0;
	bool bGo = false;       // walking on, not about to stop
	float LookYaw = 0;      // degrees from straight ahead
	double Size = 1;        // against a Seeker. Filled in by the pose
	FVector Work = FVector::ZeroVector; // the mechanic: top of the collar on the horn
};

/** The foot of the guard's staff. World space at the pose's own size, see FSunreachProxy. */
struct FSunreachStaff
{
	FVector Foot = FVector::ZeroVector, From = FVector::ZeroVector;
	bool bNew = true, bDown = true;
	float T = 0, Span = 0.5f;
	FVector2D Probe = FVector2D::ZeroVector; // where the ground is wanted
	double Floor = 0, Start = 0;             // the ground there, and where it was before
};

/**
 * The Seeker's walk, footing and builds from FCalyxAnimProxy, with work for the hands on top.
 * A visitor can be taller or shorter than a Seeker. The whole pose is worked out at the Seeker's own size, in a world divided by the visitor's scale,
 * so planted feet, the hammer and the staff stay exactly where they are put.
 * Needs the members of FCalyxAnimProxy to be protected.
 */
struct FSunreachProxy : public FCalyxAnimProxy
{
	using FCalyxAnimProxy::FCalyxAnimProxy;
	virtual void PreUpdate(UAnimInstance* Instance, float Dt) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	void Smith(struct FSunreachBones& R, const FQuat& Body);
	void Guard(struct FSunreachBones& R, const FQuat& Body, float Dt);

	FSunreachAsk Ask;
	FSunreachStaff Staff;
};

UCLASS(Transient, NotBlueprintable)
class USunreachAnimInstance : public UCalyxAnimInstance
{
	GENERATED_BODY()
protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FSunreachProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* P) override { delete static_cast<FSunreachProxy*>(P); }
};
