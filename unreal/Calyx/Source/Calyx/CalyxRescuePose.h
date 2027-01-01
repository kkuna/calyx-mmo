#pragma once
#include "CoreMinimal.h"

class ACalyxCharacter;
struct FCalyxPoseInput;

/** What a kneeling pose needs to know about a rescue. Read on the game thread from the replicated state, so nothing extra is sent. */
struct FRescueInput
{
	static FRescueInput Gather(const ACalyxCharacter& Who);

	bool bDowned = false, bHelping = false;
	float DownAge = 0;                       // seconds since this player went down, on the shared server clock
	float Revive = 0;                        // 0 to 1 through the channel, the same for both players
	bool bPartner = false;
	FVector Partner = FVector::ZeroVector;   // world space: the chest to help, or the face of whoever is helping
};

/** One kneeling pose as plain numbers. cm in mesh space: +X left, +Y forward, +Z up. Degrees, positive to the right and upwards. */
struct FRescuePose
{
	enum EChannel
	{
		HipX, HipY, HipZ, HipTurn, HipPitch,          // where the pelvis is. HipZ is only the plan, the knee on the ground decides
		Turn, Lean, Tilt,                             // the chest against the bind pose
		HeadTurn, HeadPitch, HeadTilt,
		FootX, FootY, FootTurn,                       // ball of the left foot, flat on the ground in front
		ToeX, ToeY, ToeTurn, ToePitch,                // ball of the right foot, behind the kneeling knee with its heel up
		WX, WY, WZ, WTurn, WPitch, WPX, WPY, WPZ,     // hand with the weapon, and that elbow
		FX, FY, FZ, FPX, FPY, FPZ,                    // free hand of somebody downed, and that elbow
		Num
	};
	// Spear: W is where the butt stands on the ground, then the way the point leans. Bow: W is the palm from the raised knee, then cant and pitch of the bow.
	// Spear: F is the left palm from the raised knee. Bow: F is the right palm from the top of the chest, turning with it. A helper's F is not used, that hand reaches for the friend.
	float V[Num] = {};
	float operator[](int32 I) const { return V[I]; }
	FVector At(int32 I) const { return FVector(V[I], V[I + 1], V[I + 2]); }
};

/**
 * Downed on one knee, or helping somebody who is. Decides how much of the pose is wanted and adds breath, strain and the working hand.
 * Plain numbers and no allocation, so it runs on the animation worker threads. See rescue-pose.md.
 */
struct FRescueLayer
{
	/** bSnap: first pose or a teleport. Somebody who joins late sees a player already kneeling, not falling again. */
	void Step(const FRescueInput& In, const FCalyxPoseInput& Body, bool bGround, bool bSnap, float Dt);

	static constexpr float KneeHeight = 3.7f;  // middle of the knee above the ground when her knee plate rests on it
	static constexpr float ButtLength = 78.3f; // from the spear hand to the foot of the shaft

	FRescuePose Pose;
	float Legs = 0, Chest = 0, Arms = 0; // how far each part has gone into the pose. All 0 leaves the original pose exactly as it was
	float Hurt = 1;                      // 1 downed, 0 helping
	float Relief = 0;                    // a downed player lifting her head to the one who helps
	float Push = 0, Done = 0;            // the working hand, and the lift at the end
	float Face = 0;                      // degrees the visible body turns from its capsule towards the one being helped
	FVector Partner = FVector::ZeroVector;
	bool bBow = false;                   // the weapon this pose was taken up with. It keeps its hands until the arms have let go

private:
	struct FEased { float X = 0, V = 0; void Step(float Goal, float Speed, float Dt, float Damping = 1); };
	FEased Leg, Back, Arm, Part, Ease, Turned;
	float Age = 0;
};
