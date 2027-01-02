#include "CalyxTraversalPose.h"
#include "TwoBoneIK.h"
#include "Calyx.h"
#include "Animation/AnimSequence.h"
#include "Misc/PackageName.h"
#include "UObject/StrongObjectPtr.h"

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

// ---- the recorded clips. The seconds come from what scripts/move_import.py prints
enum { Into, On, Up, Across, Clips };
const TCHAR* const Names[Clips] = { TEXT("Slide_FootOut_Into_Lfoot"), TEXT("Slide_FootOut_Loop"), TEXT("Slide_FootOut_Out_Moving_Run"), TEXT("Traversal_Hurdle_1_0_run_F_Lfoot") };
constexpr float DropFrom = 0.7f, Dropped = 1.05f;  // she lets herself fall, and is down
constexpr float RiseFrom = 0.25f, Risen = 0.75f;   // up again, and the run takes over
constexpr float LeapFrom = 0.53f, AtNear = 0.742f, AtFar = 0.838f, LandAt = 1.03f; // off the ground, over the near edge, over the far one, down
constexpr double ClipHigh = 100, ClipDeep = 50;    // the obstacle that was jumped over there

TAutoConsoleVariable<int32> CVarClips(TEXT("calyx.MoveClips"), 1, TEXT("Slide and vault with the recorded clips if they are installed. 0 is the poses made in code."));
TStrongObjectPtr<UAnimSequence> Loaded[Clips];

void Preload()
{
	static bool bAsked = false;
	if (bAsked || IsRunningDedicatedServer() || !FApp::CanEverRender()) return;
	bAsked = true;
	for (int32 N = 0; N < Clips; ++N)
	{
		const FString Path = FString(TEXT("/Game/Hunt/LocalMotion/Moves/")) + Names[N];
		if (!FPackageName::DoesPackageExist(Path))
		{
			UE_LOG(LogCalyx, Display, TEXT("Moves: the recorded slide and vault are not here, so the poses made in code stay. See scripts/move_import.py"));
			return;
		}
		LoadPackageAsync(Path, FLoadPackageAsyncDelegate::CreateLambda([N](const FName&, UPackage* Package, EAsyncLoadingResult::Type)
		{
			Loaded[N].Reset(Package ? FindObject<UAnimSequence>(Package, Names[N]) : nullptr);
			if (!Loaded[N]) UE_LOG(LogCalyx, Warning, TEXT("Moves: %s did not load. Run scripts/move_import.py again"), Names[N]);
		}));
	}
}

FQuat Mirrored(const FQuat& Q) { return FQuat(Q.X, -Q.Y, -Q.Z, Q.W); } // left for right
}

void FCalyxTraversalProxy::PreUpdate(UAnimInstance* Instance, float Dt)
{
	using namespace CalyxTraversalPose;
	FCalyxAnimProxy::PreUpdate(Instance, Dt);
	Preload();
	bool bAll = CVarClips.GetValueOnGameThread() != 0;
	for (const TStrongObjectPtr<UAnimSequence>& Clip : Loaded) bAll &= Clip.IsValid();
	for (int32 N = 0; N < Clips; ++N) Recorded[N] = bAll ? Loaded[N].Get() : nullptr;
	if (!bAll) { Now = nullptr; bRising = false; }
}

bool FCalyxTraversalProxy::Choose(const float Dt)
{
	using namespace CalyxTraversalPose;
	if (!Recorded[0]) return false;
	const bool bSlide = (In.Move == ECalyxMove::Slide || In.bLow) && !Aid.bDowned, bVault = In.Move == ECalyxMove::Vault && !Aid.bDowned;
	const bool bBow = In.Held == ECalyxWeapon::Bow;
	if (bVault)
	{
		// Where she is between the stone's edges says which moment it is, so a friend sees the hand and the stone together whatever the ping.
		const FCalyxVault& V = In.Vault;
		const double Whole = FVector::Dist2D(V.From, V.To), Along = FMath::Clamp((In.MeshToWorld.GetLocation() - V.From) | V.Way(), 0., FMath::Max(Whole, 1.));
		const double Middle = (V.Near + V.Far) * 0.5, Half = FMath::Max(V.Far - V.Near, ClipDeep) * 0.5;
		const double Near = FMath::Max(Middle - Half, 1.), Far = FMath::Clamp(Middle + Half, Near + 1, FMath::Max(Whole - 1, Near + 1));
		At = float(Along < Near ? FMath::Lerp(double(LeapFrom), double(AtNear), Along / Near) : Along < Far ? FMath::Lerp(double(AtNear), double(AtFar), (Along - Near) / (Far - Near))
			: FMath::Lerp(double(AtFar), double(LandAt), (Along - Far) / FMath::Max(Whole - Far, 1.)));
		// The clip's hips go over a stone of its own height. The capsule is lifted over this one already.
		const double Ground = FMath::Lerp(V.From.Z, V.To.Z, Along / FMath::Max(Whole, 1.)), High = V.Top - Ground, Lift = FMath::Max(In.MeshToWorld.GetLocation().Z + 2 - Ground, 0.);
		Higher = (High - ClipHigh) * FMath::Clamp(Lift / FMath::Max(High + 6, 1.), 0., 1.) - Lift;
		Now = Recorded[Across]; bMirror = bBow; bRising = false;
		return true;
	}
	if (bSlide)
	{
		const bool bGoing = Now == Recorded[Into] || Now == Recorded[On];
		if (!bGoing || bRising) { Now = Recorded[Into]; At = DropFrom; }
		else At += Dt * (Now == Recorded[Into] && At < Dropped ? 1.3f : 1.f);
		if (Now == Recorded[Into] && At >= Now->GetPlayLength()) { At -= Now->GetPlayLength(); Now = Recorded[On]; } // which begins as the other ends
		if (Now == Recorded[On]) At = FMath::Fmod(At, Now->GetPlayLength());
		Higher = 0; bMirror = !bBow; bRising = false; // the hand without the weapon is the one on the ground
		return true;
	}
	if (!Now) return false;
	if (Now == Recorded[Across]) { At += Dt; Higher = 0; return true; } // runs on while it fades
	if (Now != Recorded[Up])
	{
		// Anything else she does at once has the body to itself.
		bRising = !bAir && In.DodgeTime < 0 && In.Action == ECalAction::None && In.AttackTime < 0 && In.Velocity.Size2D() > 150;
		if (!bRising) { At += Dt; return true; }
		Now = Recorded[Up]; At = RiseFrom;
		return true;
	}
	At += Dt * FMath::Clamp(float(In.Velocity.Size2D()) / 300.f, 1.f, 1.8f);
	bRising &= At < Risen && !bAir && In.DodgeTime < 0 && In.Action == ECalAction::None && In.AttackTime < 0;
	return true;
}

void FCalyxTraversalProxy::Play(FPoseContext& Output, const float Weight)
{
	using namespace CalyxTraversalPose;
	FPoseContext Seen(Output);
	Seen.ResetToRefPose();
	FAnimationPoseData Data(Seen);
	Now->GetAnimationPose(Data, FAnimExtractContext(FMath::Clamp(double(At), 0., Now->GetPlayLength() - 1e-3), false, {}, false));
	const FBone Root(0);
	const double Raised = Seen.Pose[Root].GetLocation().Z; // the clip's own root goes over the stone, and along, which here is the capsule's work
	Seen.Pose[Root] = Seen.Pose.GetBoneContainer().GetRefPoseTransform(Root);
	Seen.Pose.NormalizeRotations();

	FBody R(Output.Pose), C(Seen.Pose);
	const int32 Count = Output.Pose.GetNumBones();
	const FBone Pelvis = R.Find(TEXT("pelvis"));
	const FBone Arm[2][3] = { { R.Find(TEXT("upperarm_l")), R.Find(TEXT("lowerarm_l")), R.Find(TEXT("hand_l")) }, { R.Find(TEXT("upperarm_r")), R.Find(TEXT("lowerarm_r")), R.Find(TEXT("hand_r")) } };
	const FBone Collar[2] = { R.Find(TEXT("clavicle_l")), R.Find(TEXT("clavicle_r")) }, Grip[2] = { R.Find(TEXT("ik_hand_l")), R.Find(TEXT("ik_hand_r")) };
	if (!Pelvis.IsValid() || !Arm[0][2].IsValid() || !Arm[1][2].IsValid()) return;
	if (Pair.Num() != Count)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const FReferenceSkeleton& Known = Bones.GetReferenceSkeleton();
		Pair.SetNumUninitialized(Count);
		Kept.SetNumZeroed(Count);
		for (const FBone I : Output.Pose.ForEachBoneIndex())
		{
			const int32 N = I.GetInt();
			const FBone P = Output.Pose.GetParentBoneIndex(I);
			Kept[N] = (P.IsValid() ? Kept[P.GetInt()] : 0) | (I == Collar[0] ? 1 : 0) | (I == Collar[1] ? 2 : 0) | (I == Arm[0][2] ? 4 : 0) | (I == Arm[1][2] ? 8 : 0);
			FString Name = Known.GetBoneName(Bones.MakeMeshPoseIndex(I).GetInt()).ToString();
			const bool bLeft = Name.EndsWith(TEXT("_l")), bRight = Name.EndsWith(TEXT("_r"));
			if (bLeft || bRight) Name = Name.LeftChop(1) + (bLeft ? TEXT("r") : TEXT("l"));
			const FBone Same = R.Find(*Name);
			Pair[N] = Same.IsValid() ? Same.GetInt() : N;
		}
	}

	// The clip in mesh space, and the other way round where the weapon is in the hand it leans on.
	TArray<FQuat, TInlineAllocator<160>> Way;
	Way.SetNumUninitialized(Count);
	for (int32 N = 0; N < Count; ++N)
	{
		const int32 From = bMirror ? Pair[N] : N;
		const FQuat Turned = C.Way(FBone(From)) * C.BindWay(FBone(From)).Inverse();
		Way[N] = (bMirror ? Mirrored(Turned) : Turned) * C.BindWay(FBone(N));
	}
	FVector Hip = C.Where(Pelvis) + FVector(0, 0, Raised + Higher);
	if (bMirror) Hip.X = -Hip.X;

	FTransform Held[2];
	for (int32 S = 0; S < 2; ++S) if (Grip[S].IsValid()) Held[S] = R.At[Grip[S].GetInt()].GetRelativeTransform(R.At[Arm[S][2].GetInt()]);
	// The weapon stays in its hand. Over a stone the arm that carries it goes on as in the run. In a slide it rests in front of her as recorded,
	// and only the hand still points the weapon where the run does. The swing of a running arm would wave it about.
	const int32 Free = In.Held == ECalyxWeapon::Bow ? 1 : 0;
	const bool bOverStone = Now == Recorded[Across];
	const uint8 Keep = uint8((Free ? 1 : 2) * (bOverStone ? 1 : 4));
	const FQuat Pointed = R.Way(Arm[1 - Free][2]);
	const FQuat Ground = Pitch(Slope.X) * Roll(Bank.X);
	R.Place(Pelvis, FMath::Lerp(R.Where(Pelvis), Ground.RotateVector(Hip), double(Weight)));
	R.Turn(Pelvis, FQuat::Slerp(R.Way(Pelvis), Ground * Way[Pelvis.GetInt()], Weight));
	TArray<uint8, TInlineAllocator<160>> Below;
	Below.SetNumZeroed(Count);
	for (int32 N = Pelvis.GetInt() + 1; N < Count; ++N)
	{
		const int32 P = Output.Pose.GetParentBoneIndex(FBone(N)).GetInt();
		Below[N] = P == Pelvis.GetInt() || (P > 0 && Below[P]);
		if (!Below[N] || (Kept[N] & Keep)) continue;
		FTransform& Local = Output.Pose[FBone(N)];
		Local.SetRotation(FQuat::Slerp(Local.GetRotation(), (Way[P].Inverse() * Way[N]).GetNormalized(), Weight).GetNormalized());
	}
	R.Solve(0);
	if (!bOverStone) R.Turn(Arm[1 - Free][2], FQuat::Slerp(R.Way(Arm[1 - Free][2]), Ground * Pitch(8) * Pointed, Weight));

	if (bOverStone && In.Move == ECalyxMove::Vault)
	{
		// The palm on the stone that is really there.
		const FCalyxVault& V = In.Vault;
		const FVector Stone = V.From + V.Way() * (V.Near + FMath::Min(18., (V.Far - V.Near) * 0.5));
		FVector Goal = In.MeshToWorld.InverseTransformPosition(FVector(Stone.X, Stone.Y, V.Top + 6));
		Goal.X += Free ? -32 : 32;
		const float W = Weight * FMath::SmoothStep(-52.f, -30.f, float(Goal.Y)) * (1 - FMath::SmoothStep(50.f, 72.f, float(Goal.Y)));
		if (W > 0.001f)
		{
			const FVector Palm = FMath::Lerp(R.Where(Arm[Free][2]), Goal, double(W)), Elbow = R.Where(Arm[Free][1]) + FVector(Free ? -10 : 10, -10, 0);
			R.Limb(Arm[Free][0], Arm[Free][1], Arm[Free][2], Palm, Elbow, R.Way(Arm[Free][2]));
		}
	}
	for (int32 S = 0; S < 2; ++S)
	{
		if (!Grip[S].IsValid()) continue;
		const FTransform To = Held[S] * R.At[Arm[S][2].GetInt()];
		R.Place(Grip[S], To.GetLocation());
		R.Turn(Grip[S], To.GetRotation());
	}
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
	P.Hip = FVector(-7 * Out * Up, 4, 90 - 57 * Up); // the capsule is lifted over the stone already, so this is how low she keeps over it
	P.HipTurn = 16 * Out * Up; P.HipPitch = FMath::Lerp(-20.f, 14.f, Through) * Up;
	P.Turn = 8 * Out * Up; P.Lean = -36 * Up * (1 - 0.5f * Through);
	P.HeadPitch = -4 * Up;
	const int32 Front = Out > 0 ? 1 : 0, Back = 1 - Front;
	P.Foot[Front] = FVector(-14 * Out, FMath::Lerp(10.f, 46.f, Through), 9 + 5 * Up); P.FootPitch[Front] = 12 * Up;
	P.Knee[Front] = FVector(-10 * Out, 40, 30);
	P.Foot[Back] = FVector(-2 * Out, FMath::Lerp(-34.f, 22.f, Through), 11 + 9 * Up); P.FootPitch[Back] = -34 * Up;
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
	const bool bClip = Choose(Dt);
	const bool bWanted = bSlide || In.bLow || bRising || (bVault && (bClip || In.MoveTime < 0.8f * In.Vault.Seconds)); // and back into the run as she lands
	// Down quickly, up a little slower. Held down by a ceiling she creeps on in the same pose.
	Share.Step(bWanted ? 1.f : 0.f, bWanted ? 24.f : 15.f, Dt);
	if (Share.X < 0.003f && !bWanted) { Share = Slope = Bank = FSpring(); Now = nullptr; return true; }
	const float Travel = In.Velocity.Size2D() > 50 ? float(In.Velocity.Rotation().Yaw) : LastTravel;
	const float Turned = Dt > 1e-4f && Share.X > 0.2f ? FRotator::NormalizeAxis(Travel - LastTravel) / Dt : 0.f;
	LastTravel = Travel;
	Slope.Step(FMath::Clamp(In.Climb, -35.f, 20.f), 14.f, Dt);
	Bank.Step(FMath::Clamp(Turned * 0.25f, -10.f, 10.f), 10.f, Dt);
	const float Weight = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Share.X, 0.f, 1.f));
	if (bClip) Play(Output, Weight);
	else Lay(Output.Pose, bOver ? Over() : Slide(), Weight);
	return true;
}
