#pragma once
#include "CoreMinimal.h"
#include "CalyxWeaponData.h"

struct FCalyxPoseInput;
class UCalyxKit;

/** One fighting pose as plain numbers. Lengths are cm in mesh space: +X left, +Y forward, +Z up. Angles are degrees, turns are positive to the right. */
struct FBattlePose
{
	enum EChannel
	{
		HipX, HipY, HipZ, HipTurn, HipPitch,     // added to the hips of the walk, jog or idle
		Turn, Lean, Tilt, Nod,                   // chest heading against the body, then how far it leans back, its tilt and the head's nod
		RX, RY, RZ, RTurn, RPitch, RPX, RPY, RPZ, // right palm from between the shoulders, the spear's direction, and where the elbow points
		LX, LY, LZ, LTurn, LPitch, LPX, LPY, LPZ, // left palm, the way the shield faces, and that elbow
		Follow,                                  // how far the arms follow the aim up and down
		Num
	};
	// With the bow: R is the string hand's distance from the nock, RTurn is 1 while that hand belongs to the string and RPitch opens its fingers.
	// L is the bow hand, LTurn cants the top of the bow to the right and LPitch tips it up.
	float V[Num] = {};
	float operator[](int32 I) const { return V[I]; }
	FVector At(int32 I) const { return FVector(V[I], V[I + 1], V[I + 2]); }
};

/**
 * The fighting layer for one weapon. Works out which pose is wanted and how strongly, from the pose input alone.
 * Plain numbers and no allocation, so it runs on the animation worker threads.
 */
struct FBattleLayer
{
	/** Natural: recorded blows at their own speed. Under those she simply keeps her stance, so that everything before and after joins on to it. */
	void Step(const FCalyxPoseInput& In, bool bBow, float Dt, const UCalyxKit* Natural = nullptr);

	FBattlePose Pose;
	float Weight = 0;    // 0 leaves the original pose exactly as it was
	float Draw = 0;      // how far back the string hand belongs, 0 to 1
	float Blow = 0;      // how much of Weight is an action and its follow-through, and not what is held between actions
	ECalAction Doing() const { return Act; }
	/** Where the action is: 1 the blow lands, 2 recovery begins, 3 the action ends, 4 the follow-through is over. */
	float Phase() const;
	/** The same in seconds since the press, at the pace of the table, and whether it was broken off. Every blow has another number. */
	float Seconds() const { return Age; }
	bool IsBroken() const { return Cut < 1; }
	int32 Number() const { return Count; }
	bool bKit = false;   // this character has used the full kit, so the two-handed trial grip on the spear is retired

private:
	ECalAction Act = ECalAction::None, FedAct = ECalAction::None; // being played, and last asked for
	float Age = 0, FedAge = -1;
	int32 Count = 0;
	float Clip = 0, Hold = 0, HoldV = 0, Guard = 0, GuardV = 0;
	float Cut = 1;       // falls to 0 when an action is broken off
	float DrawnAt = 0;
	FBattlePose From;    // what the last action still adds while the next one takes over
	float FromWeight = 0, FromTime = 0, FromDraw = 0;
};
