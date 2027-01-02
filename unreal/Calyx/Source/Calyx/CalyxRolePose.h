#pragma once
#include "CoreMinimal.h"
#include "CalyxWeaponData.h"

struct FCalyxPoseInput;

/**
 * One pose with the maul, the pulse staff or the Mender's staff as plain numbers. cm in mesh space: +X left, +Y forward, +Z up.
 * Angles are degrees, turns are positive to the right and pitches upwards. The first nine channels are those of FBattlePose.
 */
struct FRolePose
{
	enum EChannel
	{
		HipX, HipY, HipZ, HipTurn, HipPitch,              // added to the hips of the walk, jog or idle
		Turn, Lean, Tilt, Nod,                            // chest heading against the body, how far it leans back, its tilt and the head's nod
		RX, RY, RZ, STurn, SPitch, FTurn, FPitch, RPX, RPY, RPZ, // right palm from between the shoulders, where the shaft points, where the striking face looks, and that elbow
		Two, Slide, LX, LY, LZ, LTurn, LPitch, LRoll, Open, LPX, LPY, LPZ, // left hand: 1 on the shaft, how far up it. Otherwise its palm, fingers, roll, 1 open or 2 pointing, and that elbow
		Legs,                                             // 0 takes the feet only while she stands, 1 on the move as well
		FLX, FLY, FLZ, FLTurn, FLHeel, FRX, FRY, FRZ, FRTurn, FRHeel, // balls of the feet, which way they turn, and how far the heel is up
		Follow,                                           // how far the arms follow the aim up and down
		Spin,                                             // the whole body about the vertical
		Num
	};
	float V[Num] = {};
	float operator[](int32 I) const { return V[I]; }
	FVector At(int32 I) const { return FVector(V[I], V[I + 1], V[I + 2]); }
};

/**
 * The fighting layer for the three weapons of Part 8. Works everything out from the pose input, so other players get the same motion.
 * A blow starts from wherever the body is, at the speed it has. Plain numbers and no allocation: it runs on the animation worker threads.
 * See role-pose.md.
 */
struct FRoleLayer
{
	void Step(const FCalyxPoseInput& In, float Dt);

	ECalyxWeapon Weapon() const { return Kind; }
	static bool Draws(ECalyxWeapon Weapon) { return Weapon == ECalyxWeapon::Maul || Weapon == ECalyxWeapon::Pulse || Weapon == ECalyxWeapon::Mender; }
	/** How she carries it between fights. Only the arm channels are used. */
	static const FRolePose& Carry(ECalyxWeapon Weapon);

	FRolePose Pose;
	float Weight = 0; // 0 leaves the walk, jog or idle as it is, with the weapon carried
	float Blow = 0;   // how much of Weight is an action and its follow-through
	ECalAction Doing() const { return Act; }
	/** Where the action is, as in FBattleLayer. */
	float Phase() const;
	/** She strikes the second way of a blow that has two. */
	bool Back() const { return bOther; }
	float Turned = 0; // degrees the whole drawn body is ahead of its capsule, in a whirlwind

private:
	void Begin(const FCalyxPoseInput& In, float At);
	void Path(float T, FRolePose& Out) const;

	ECalyxWeapon Kind = ECalyxWeapon::Maul; // the weapon the numbers below belong to
	ECalAction Act = ECalAction::None, FedAct = ECalAction::None;
	int32 Track = 0;
	bool bOther = false;                    // the second way of a blow that has two
	float Age = 0, FedAge = -1; // Age runs at the data's own pace, whatever Overdrive does to the clock
	float Hold = 0, HoldV = 0, Load = 0, LoadV = 0, Mend = 0, MendV = 0;
	float Cut = 1, FromWeight = 0, FromTime = 0;
	float SpinV = 0, Breath = 0;
	bool bTurning = false;
	// The way in: from where the body was to a point on the blow's own path, with both speeds kept.
	FRolePose Start, StartV, Join, JoinV, Speed;
	float EnterAt = 0, JoinAt = 0;
};
