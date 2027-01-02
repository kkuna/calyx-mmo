#pragma once
#include "CoreMinimal.h"
#include "CalyxAnim.h"
#include "CalyxTraversalPose.generated.h"

/** One pose of a traversal move as plain numbers. cm in mesh space: +X left, +Y forward, +Z up. Degrees, positive to the right and upwards. */
struct FTraversalPose
{
	FVector Hip = FVector(0, 0, 90);
	float HipTurn = 0, HipPitch = 0, Turn = 0, Lean = 0, HeadPitch = 0; // against the bind pose
	FVector Foot[2] = { FVector(9, 0, 8), FVector(-9, 0, 8) };          // the ankles, left then right
	float FootPitch[2] = {};
	FVector Knee[2] = { FVector(6, 40, 20), FVector(-6, 40, 20) };      // the way each knee points, from the middle of its leg
	FVector Free = FVector::ZeroVector;                                 // the palm of the hand without the weapon
	float Hand = 0;                                                     // how far that hand goes there
};

/**
 * The Seeker's pose with the slide and the vault on top. It is a class of its own so that the pose underneath needs to know nothing about it:
 * the run goes on below, and she is back in step when a move ends. It plays recorded clips where scripts/move_import.py has brought them, and poses
 * made here where not. See traversal-moves.md.
 */
struct FCalyxTraversalProxy : public FCalyxAnimProxy
{
	using FCalyxAnimProxy::FCalyxAnimProxy;
	virtual void PreUpdate(UAnimInstance* Instance, float Dt) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	FTraversalPose Slide() const;
	FTraversalPose Over() const;
	void Lay(FCompactPose& Pose, const FTraversalPose& Goal, float Weight) const;
	/** Which second of which clip belongs to this moment, and how much higher her hips go than in it. False when none does. */
	bool Choose(float Dt);
	void Play(FPoseContext& Output, float Weight);

	const UAnimSequence* Recorded[4] = {}; // into the slide, sliding on, up again, over. All or none
	const UAnimSequence* Now = nullptr;
	float At = 0;
	double Higher = 0;
	bool bRising = false, bMirror = false;
	TArray<int32> Pair;    // the same bone on the other side
	TArray<uint8> Kept;    // bits 1 and 2: the left and the right arm and what hangs on them. 4 and 8: from the hand on

	FSpring Share, Slope, Bank;
	float LastTravel = 0;
	bool bOver = false; // the last move was a vault
};

UCLASS(Transient, NotBlueprintable)
class UCalyxTraversalAnimInstance : public UCalyxAnimInstance
{
	GENERATED_BODY()
protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FCalyxTraversalProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* P) override { delete static_cast<FCalyxTraversalProxy*>(P); }
};
