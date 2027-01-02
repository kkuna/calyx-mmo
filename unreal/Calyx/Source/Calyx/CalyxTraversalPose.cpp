#include "CalyxTraversalPose.h"
#include "TwoBoneIK.h"

namespace CalyxTraversalPose
{
using FBone = FCompactPoseBoneIndex;

FQuat Yaw(const float Deg) { return FQuat(FVector::UpVector, FMath::DegreesToRadians(Deg)); }   // to the right
FQuat Pitch(const float Deg) { return FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Deg)); } // upwards: the body's left is X
FQuat Roll(const float Deg) { return FQuat(FVector::RightVector, FMath::DegreesToRadians(Deg)); }    // to the right

/** The pose in mesh space. Only turns bones, and moves the hips, so lengths and builds stay what they were. */
struct FBody
{
	explicit FBody(FCompactPose& In) : Pose(In)
	{
		At.SetNumUninitialized(Pose.GetNumBones());
		Bind.SetNumUninitialized(Pose.GetNumBones());
		for (const FBone I : Pose.ForEachBoneIndex())
		{
			const FBone P = Pose.GetParentBoneIndex(I);
			Bind[I.GetInt()] = P.IsValid() ? Pose.GetRefPose(I) * Bind[P.GetInt()] : Pose.GetRefPose(I);
		}
		Solve(0);
	}
	FBone Find(const TCHAR* Name) const
	{
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		const int32 I = Bones.GetPoseBoneIndexForBoneName(FName(Name));
		return I == INDEX_NONE ? FBone(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(I));
	}
	void Solve(const int32 From)
	{
		for (int32 N = From; N < At.Num(); ++N)
		{
			const FBone I(N), P = Pose.GetParentBoneIndex(I);
			At[N] = P.IsValid() ? Pose[I] * At[P.GetInt()] : Pose[I];
		}
	}
	void Turn(const FBone I, const FQuat& To)
	{
		const FBone P = Pose.GetParentBoneIndex(I);
		Pose[I].SetRotation((P.IsValid() ? At[P.GetInt()].GetRotation().Inverse() * To : To).GetNormalized());
		Solve(I.GetInt());
	}
	void Place(const FBone I, const FVector& To)
	{
		const FBone P = Pose.GetParentBoneIndex(I);
		Pose[I].SetTranslation(P.IsValid() ? At[P.GetInt()].InverseTransformPosition(To) : To);
		Solve(I.GetInt());
	}
	FVector Where(const FBone I) const { return At[I.GetInt()].GetLocation(); }
	FQuat Way(const FBone I) const { return At[I.GetInt()].GetRotation(); }
	FQuat BindWay(const FBone I) const { return Bind[I.GetInt()].GetRotation(); }

	/** Brings the end of a limb to a place, with its joint towards a point. The end keeps the heading given. */
	void Limb(const FBone A, const FBone B, const FBone C, const FVector& Goal, const FVector& Joint, const FQuat& End)
	{
		const FVector Root = Where(A), Mid = Where(B), Tip = Where(C);
		FVector NewMid, NewTip;
		AnimationCore::SolveTwoBoneIK(Root, Mid, Tip, Joint, Goal, NewMid, NewTip, false, 1, 1);
		Turn(A, FQuat::FindBetweenVectors(Mid - Root, NewMid - Root) * Way(A));
		Turn(B, FQuat::FindBetweenVectors(Where(C) - Where(B), NewTip - Where(B)) * Way(B));
		Turn(C, End);
	}

	FCompactPose& Pose;
	TArray<FTransform, TInlineAllocator<160>> At, Bind;
};
}

FTraversalPose FCalyxTraversalProxy::Slide() const
{
	// Down on the left hip, the right foot ahead, the left leg folded under it, leaning back on the hand without the weapon.
	FTraversalPose P;
	const float Shake = FMath::Clamp(float(In.Velocity.Size2D()) / 700.f, 0.f, 1.f);
	const float Time = FMath::Max(In.MoveTime, 0.f);
	const float Jolt = Shake * (0.9f * FMath::Sin(Time * 41) + 0.6f * FMath::Sin(Time * 67 + 1)); // the ground under her
	const float Out = In.Held == ECalyxWeapon::Bow ? -1.f : 1.f; // the side of the free hand
	P.Hip = FVector(0, -14, 27 + 0.5f * Jolt);
	P.HipTurn = -14 * Out; P.HipPitch = 34;
	P.Turn = 10 * Out; P.Lean = 30 + 0.6f * Jolt;
	P.HeadPitch = 2;
	const int32 Front = Out > 0 ? 1 : 0, Back = 1 - Front;
	P.Foot[Front] = FVector(-7 * Out, 66, 13 + 0.7f * Jolt); P.FootPitch[Front] = 34;
	P.Knee[Front] = FVector(-4 * Out, 6, 40);
	P.Foot[Back] = FVector(4 * Out, 22, 11); P.FootPitch[Back] = -18;
	P.Knee[Back] = FVector(40 * Out, 18, 16);
	P.Free = FVector(44 * Out, -42, 9 + 0.8f * Jolt);
	P.Hand = 1;
	return P;
}

FTraversalPose FCalyxTraversalProxy::Over() const
{
	// The free hand goes down on the obstacle, the hips rise past it, and both legs are drawn up and swung through on the other side.
	FTraversalPose P;
	const FCalyxVault& V = In.Vault;
	const float T = V.Seconds > 0 ? FMath::Clamp(In.MoveTime / V.Seconds, 0.f, 1.f) : 1.f;
	const float Up = FMath::Sin(UE_PI * T), Through = FMath::SmoothStep(0.25f, 0.8f, T);
	const float Out = In.Held == ECalyxWeapon::Bow ? -1.f : 1.f;
	P.Hip = FVector(-7 * Out * Up, 4, 90 - 32 * Up);
	P.HipTurn = 16 * Out * Up; P.HipPitch = FMath::Lerp(-20.f, 14.f, Through) * Up;
	P.Turn = 8 * Out * Up; P.Lean = -36 * Up * (1 - 0.5f * Through);
	P.HeadPitch = -4 * Up;
	const int32 Front = Out > 0 ? 1 : 0, Back = 1 - Front;
	P.Foot[Front] = FVector(-14 * Out, FMath::Lerp(10.f, 46.f, Through), 9 + 26 * Up); P.FootPitch[Front] = 12 * Up;
	P.Knee[Front] = FVector(-10 * Out, 40, 30);
	P.Foot[Back] = FVector(-2 * Out, FMath::Lerp(-34.f, 22.f, Through), 11 + 30 * Up); P.FootPitch[Back] = -34 * Up;
	P.Knee[Back] = FVector(4 * Out, 44, 14);
	const FVector On = V.From + V.Way() * (V.Near + 18);
	P.Free = In.MeshToWorld.InverseTransformPosition(FVector(On.X, On.Y, V.Top + 5)) + FVector(24 * Out, 0, 0);
	P.Hand = FMath::SmoothStep(-50.f, -28.f, float(P.Free.Y)) * (1 - FMath::SmoothStep(55.f, 78.f, float(P.Free.Y)));
	return P;
}

void FCalyxTraversalProxy::Lay(FCompactPose& Pose, const FTraversalPose& Goal, const float Weight) const
{
	using namespace CalyxTraversalPose;
	FBody R(Pose);
	const FBone Pelvis = R.Find(TEXT("pelvis")), Neck = R.Find(TEXT("neck_01")), Head = R.Find(TEXT("head"));
	const FBone Spine[5] = { R.Find(TEXT("spine_01")), R.Find(TEXT("spine_02")), R.Find(TEXT("spine_03")), R.Find(TEXT("spine_04")), R.Find(TEXT("spine_05")) };
	const FBone Leg[2][3] = { { R.Find(TEXT("thigh_l")), R.Find(TEXT("calf_l")), R.Find(TEXT("foot_l")) }, { R.Find(TEXT("thigh_r")), R.Find(TEXT("calf_r")), R.Find(TEXT("foot_r")) } };
	const FBone Arm[2][3] = { { R.Find(TEXT("upperarm_l")), R.Find(TEXT("lowerarm_l")), R.Find(TEXT("hand_l")) }, { R.Find(TEXT("upperarm_r")), R.Find(TEXT("lowerarm_r")), R.Find(TEXT("hand_r")) } };
	const FBone Grip[2] = { R.Find(TEXT("ik_hand_l")), R.Find(TEXT("ik_hand_r")) };
	if (!Pelvis.IsValid() || !Head.IsValid() || !Neck.IsValid() || !Spine[4].IsValid() || !Leg[1][2].IsValid() || !Arm[1][2].IsValid()) return;

	// The whole pose lies along the ground, and banks a little into a turn.
	const FQuat Ground = Pitch(Slope.X) * Roll(Bank.X);
	FTransform Held[2];
	FVector AnkleWas[2];
	FQuat FootWas[2];
	for (int32 S = 0; S < 2; ++S)
	{
		AnkleWas[S] = R.Where(Leg[S][2]);
		FootWas[S] = R.Way(Leg[S][2]);
		if (Grip[S].IsValid()) Held[S] = R.At[Grip[S].GetInt()].GetRelativeTransform(R.At[Arm[S][2].GetInt()]);
	}
	const FQuat Pelvic = Ground * Yaw(Goal.HipTurn) * Pitch(Goal.HipPitch), Chest = Ground * Yaw(Goal.Turn) * Pitch(Goal.Lean);
	R.Place(Pelvis, FMath::Lerp(R.Where(Pelvis), Ground.RotateVector(Goal.Hip), double(Weight)));
	R.Turn(Pelvis, FQuat::Slerp(R.Way(Pelvis), Pelvic * R.BindWay(Pelvis), Weight));
	for (int32 N = 0; N < 5; ++N) R.Turn(Spine[N], FQuat::Slerp(R.Way(Spine[N]), FQuat::Slerp(Pelvic, Chest, (N + 1) / 5.f) * R.BindWay(Spine[N]), Weight));
	const FQuat Look = Yaw(FMath::Clamp(FRotator::NormalizeAxis(In.ViewYaw - In.ActorYaw), -50.f, 50.f) * 0.6f) * Pitch(Goal.HeadPitch);
	R.Turn(Neck, FQuat::Slerp(R.Way(Neck), FQuat::Slerp(Chest, Look, 0.5f) * R.BindWay(Neck), Weight));
	R.Turn(Head, FQuat::Slerp(R.Way(Head), Look * R.BindWay(Head), Weight));
	for (int32 S = 0; S < 2; ++S)
	{
		const FVector Ankle = FMath::Lerp(AnkleWas[S], Ground.RotateVector(Goal.Foot[S]), double(Weight));
		const FVector Joint = (R.Where(Leg[S][0]) + Ankle) * 0.5 + Ground.RotateVector(FMath::Lerp(FVector(0, 40, 10), Goal.Knee[S], double(Weight)));
		R.Limb(Leg[S][0], Leg[S][1], Leg[S][2], Ankle, Joint, FQuat::Slerp(FootWas[S], Ground * Pitch(Goal.FootPitch[S]) * R.BindWay(Leg[S][2]), Weight));
	}
	const int32 Free = In.Held == ECalyxWeapon::Bow ? 1 : 0;
	if (const float W = Weight * Goal.Hand; W > 0.001f)
	{
		const FVector Palm = FMath::Lerp(R.Where(Arm[Free][2]), Ground.RotateVector(Goal.Free), double(W));
		const FVector Elbow = (R.Where(Arm[Free][0]) + Palm) * 0.5 + FVector(Free ? -14 : 14, -40, 6);
		const FQuat Was = R.Way(Arm[Free][1]).Inverse() * R.Way(Arm[Free][2]); // the wrist stays as it is
		R.Limb(Arm[Free][0], Arm[Free][1], Arm[Free][2], Palm, Elbow, R.Way(Arm[Free][2]));
		R.Turn(Arm[Free][2], R.Way(Arm[Free][1]) * Was);
	}
	// The weapons hang on bones of their own.
	for (int32 S = 0; S < 2; ++S)
	{
		if (!Grip[S].IsValid()) continue;
		const FTransform To = Held[S] * R.At[Arm[S][2].GetInt()];
		R.Place(Grip[S], To.GetLocation());
		R.Turn(Grip[S], To.GetRotation());
	}
}

bool FCalyxTraversalProxy::Evaluate(FPoseContext& Output)
{
	const float Dt = Step; // the pose below uses it up
	FCalyxAnimProxy::Evaluate(Output);
	const bool bSlide = In.Move == ECalyxMove::Slide && !Aid.bDowned;
	const bool bVault = In.Move == ECalyxMove::Vault && !Aid.bDowned;
	if (bSlide || bVault) bOver = bVault;
	const bool bWanted = bSlide || In.bLow || (bVault && In.MoveTime < 0.8f * In.Vault.Seconds); // and back into the run as she lands
	// Down quickly, up a little slower. Held down by a ceiling she creeps on in the same pose.
	Share.Step(bWanted ? 1.f : 0.f, bWanted ? 24.f : 15.f, Dt);
	if (Share.X < 0.003f && !bWanted) { Share = Slope = Bank = FSpring(); return true; }
	const float Travel = In.Velocity.Size2D() > 50 ? float(In.Velocity.Rotation().Yaw) : LastTravel;
	const float Turned = Dt > 1e-4f && Share.X > 0.2f ? FRotator::NormalizeAxis(Travel - LastTravel) / Dt : 0.f;
	LastTravel = Travel;
	Slope.Step(FMath::Clamp(In.Climb, -35.f, 20.f), 14.f, Dt);
	Bank.Step(FMath::Clamp(Turned * 0.25f, -10.f, 10.f), 10.f, Dt);
	Lay(Output.Pose, bOver ? Over() : Slide(), FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Share.X, 0.f, 1.f)));
	return true;
}
