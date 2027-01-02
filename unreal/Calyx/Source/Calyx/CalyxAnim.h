#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "CalyxBattlePose.h"
#include "CalyxCharacter.h"
#include "CalyxFooting.h"
#include "CalyxKit.h"
#include "CalyxMotion.h"
#include "CalyxRescuePose.h"
#include "CalyxRolePose.h"
#include "CalyxTrial.h"
#include "CalyxAnim.generated.h"

class UAnimSequence;

/** What a build does to everything skinned to one bone: a scale in that bone's own axes, X along it. 1 is the sculpted build and changes nothing. */
FVector CalyxGirth(FName Bone, uint8 Build);

struct FSpring
{
	float X = 0, V = 0;
	/** Damping 1 settles without overshoot, lower values swing past and back. */
	void Step(float Target, float Omega, float Dt, float Damping = 1);
};

/** One foot. Everything is measured at the ball, the part that really stays on the ground. */
struct FFootLock
{
	bool bLocked = false, bArmed = true;
	FVector Pos = FVector::ZeroVector; // where the ball is held, world space
	FSpring OffX, OffY;                // world offset from the clip: exact while locked, springs back in the air
	FSpring Lift, Ground, Clear;       // a catch-up step, settling onto the ground, and the least height while it travels
	float Pace = 0;                    // speed over the ground, cm/s
	float HeldYaw = 0, Turn = 0;       // world heading kept while planted, and the turn that needs in body space
	float SinceRelease = 1;

	// The ground under it. Filled in on the game thread between evaluations.
	FFootGround Under;
	FVector2D Probe = FVector2D::ZeroVector, Reach = FVector2D::ZeroVector; // where to look next, and how far ahead
	bool bProbe = false, bSettled = false; // settled: the ground under a planted foot is known and needs no more traces
	// Height above the body's own level. Slopes are followed exactly, and only the jump at a step is eased.
	float Rise = 0;
	FSpring Ease, GradeX, GradeY;
	double LastTop = 0;
	FVector2D LastXY = FVector2D::ZeroVector;
};

#if WITH_EDITOR
/** What posing one Seeker has cost since the last call: middle, 95th percentile and number of poses, in microseconds. For check_stride.py. */
FVector CalyxPoseCost();
#endif

/**
 * Hand-written pose: captured clips, or without them eight-way walk and jog clips on one shared stride. Then lean, torso lead, dodge, feet fitted to the ground and hands on the weapon.
 * Runs on the animation worker threads for every visible character.
 */
struct FCalyxAnimProxy : public FAnimInstanceProxy
{
	using FAnimInstanceProxy::FAnimInstanceProxy;
	virtual void PreUpdate(UAnimInstance* Instance, float Dt) override;
	virtual bool Evaluate(FPoseContext& Output) override;
	virtual void PostUpdate(UAnimInstance* Instance) const override;

	FCalyxPoseInput In;
	FRescueInput Aid;             // downed, or helping somebody who is
	FCalyxPoseReport Report;
	TArray<const UAnimSequence*, TInlineAllocator<16>> Jog; // 8 unarmed then 8 armed
	TArray<const UAnimSequence*, TInlineAllocator<16>> Walk; // the same order
	const FClipMarkers* WalkMarks = nullptr;
	const UAnimSequence* Idle = nullptr;
	const UAnimSequence* IdleArmed = nullptr;
	const UCalyxKit* Kits[3] = {};           // recorded fighting for the spear and the bow, as Fight, and for the weapon of Role
	const UCalyxMotionSet* Motion = nullptr; // the captured clips. Without them everything below works as it did before

protected:
	void UpdateHeading(float Dt);
	void UpdateGait(float Dt);
	void UpdateTerrain(float Dt);
	void UpdateRise(FFootLock& F, const FVector2D& XY, float Contact, float Dt);
	void UpdateDodge(float Dt);
	void SampleLocomotion(FPoseContext& Output);
	void SampleMotion(FPoseContext& Output);
	void SampleKit(FPoseContext& Output);
	void SampleBlow(FPoseContext& Output, const UCalyxKit& Set);
	void Shape(FCompactPose& Pose);
	void Fill(FCompactPose& Pose) const;
	float Step = 0;
	double Clock = 0;
	float Phase = 0, MoveWeight = 0;
	float DirWeight[8] = {1, 0, 0, 0, 0, 0, 0, 0};
	FSpring DirEase[8], MoveEase, GaitEase, Pace; // springs, because a blend or stride rate that starts at full speed throws the swinging foot
	FSpring Heading, Steady, Restless;            // where the visible body faces, how far a raised weapon pins it, and quick back-and-forth input
	float FlipYaw = 0, SinceFlip = 9, CapsuleYaw = 0;
	bool bShuffle = false;
	float StrideScale = 1, PivotTime = 0;
	FVector StrideDir = FVector(0, 1, 0); // mesh space
	FVector LastVelocity = FVector::ZeroVector, LastBody = FVector::ZeroVector;
	float LastYaw = 0, TurnSide = 1;
	double LeftGround = 0; // the height she last stood at
	FSpring LeanX, LeanY, ChestX, ChestY, ArmX, ArmY; // world space, so a fast turn does not smear them
	FSpring Twist, HeadYaw, Sprint, Drop, SoftLand, Carry; // soft: how much of a captured landing's crouch is given back
	FSpring DodgeX, DodgeY, DodgeLeg, Crouch;
	FSpring KeepMove[3], KeepTurn[3]; // how far the shaft of a maul or a staff gives way to her body: the fist, and the way it points
	ECalyxWeapon KeptFor = ECalyxWeapon::Spear;  // the weapon they belong to
	FVector DodgeDir = FVector(1, 0, 0); // world space
	float LastDodge = -1;
	int32 LeadFoot = 0;
	FFootLock Feet[2];
	bool bFirst = true, bAir = false;
	float Gait = 0, SlowTime = 0; // 1 is a walk, 0 a jog
	bool bWalk = false;
	float GroundNear = 0;         // how much the ground counts at this distance
	FSpring Hips, HillX, HillY;   // hip height, and the climb along the path in world space
	FBattleLayer Fight[2];        // spear and shield, then bow. See design/battle-pose.md
	FCalKitPlayer KitPlayer;      // plays the recorded clips of the weapon in hand, if they are installed
	FCalKitPose Kit;
	FSpring KitShare;             // 1 while a recorded clip plays for what she does, 0 for the drawn poses
	int32 KitOf = 1;
	const UCalyxKit* KitSet = nullptr;
	int32 KitClip = 0;            // the last clip and second of a weapon with a shaft
	float KitTime = 0;
	float KitBreath = 0;
	FCalBlowPlayer BlowPlayer;    // a kit that plays at its own speed: the spear
	FCalBlowNow Blow;
	FSpring BlowLegs, BlowStep;   // how far her hips and legs are in the clip, and how far the server's step belongs to it
	const UAnimSequence* BlowClip = nullptr; // the last one, for the legs on their way back
	bool bLifted[2] = {};         // a foot the clip has in the air
	FRoleLayer Role;              // the maul and the two staffs. See role-pose.md
	float Fighting = 0;           // the strongest of the three
	FRescueLayer Rescue;          // kneeling, over everything else. See rescue-pose.md
#if !UE_BUILD_SHIPPING
	FCalBlowPlayer Trial;         // clips on trial, in a film and nowhere else
#endif
	uint8 Build = 1;              // 0 slight, 1 as sculpted, 2 broad. Girth only, see Fill
	FCalMotionPlayer Player;      // plays the captured clips. See movement.md
	FVector Trail = FVector::ZeroVector;  // how far the visible body is from its capsule, world space
	FVector SeenBall[2] = {}, SeenSpeed[2] = {}; // where the feet of the last pose were in the body's frame, and their speed there
	float FallSpeed = 0;
	bool bSeeker = false; // a player, not one of the townspeople
	uint32 Seed = 0;
	bool bMoved = false, bWasAir = false; // moved: first pose, teleport or large correction
};

UCLASS(Transient, NotBlueprintable)
class UCalyxAnimInstance : public UAnimInstance
{
	GENERATED_BODY()
public:
	UCalyxAnimInstance();
	UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Jog;
	UPROPERTY() TArray<TObjectPtr<UAnimSequence>> Walk;
	UPROPERTY() TObjectPtr<UAnimSequence> Idle;
	UPROPERTY() TObjectPtr<UAnimSequence> IdleArmed;
protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FCalyxAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* P) override { delete static_cast<FCalyxAnimProxy*>(P); }
};
