// The hands of the two people of Sunreach. Legs, walk and footing are the Seeker's own. See people.md.
#include "SunreachPose.h"
#include "SunreachMotion.h"
#include "SunreachVisitor.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"

namespace SunreachPose // named, since a unity build shares short names between files
{
const FVector UpAxis(0, 0, 1), FwdAxis(0, 1, 0), LeftAxis(1, 0, 0); // mesh space
FQuat Turned(double Deg) { return FQuat(UpAxis, FMath::DegreesToRadians(Deg)); }
FQuat Raised(double Deg) { return FQuat(LeftAxis, FMath::DegreesToRadians(Deg)); }
FQuat Axes(const FVector& X, const FVector& Z) { return FRotationMatrix::MakeFromXZ(X, Z).ToQuat(); }

/** How far a rotation turns about an axis, in radians from -pi to pi. */
double TwistOf(const FQuat& Q, const FVector& Axis) { return FMath::UnwindRadians(2 * FMath::Atan2(FVector(Q.X, Q.Y, Q.Z) | Axis, Q.W)); }

// Right hand: fingers -X, palm +Y, thumb +Z. The left hand mirrors every axis. As in CalyxAnim.cpp.
FQuat HandOn(int32 S, const FVector& Thumb, const FVector& Fingers) { return S ? FRotationMatrix::MakeFromZX(Thumb, -Fingers).ToQuat() : FRotationMatrix::MakeFromZX(-Thumb, Fingers).ToQuat(); }
/** From the wrist to the middle of a closed fist. */
FVector FistFrom(int32 S, const FQuat& Hand) { const double M = S ? 1 : -1; return Hand.RotateVector(FVector(-8.5 * M, 3 * M, 0)); }

const FName Arms[2][3] = { { "upperarm_l", "lowerarm_l", "hand_l" }, { "upperarm_r", "lowerarm_r", "hand_r" } };
const FName Blades[2] = { "clavicle_l", "clavicle_r" };
const FName Twists[2][4] = { { "upperarm_twist_01_l", "upperarm_twist_02_l", "lowerarm_twist_02_l", "lowerarm_twist_01_l" }, { "upperarm_twist_01_r", "upperarm_twist_02_r", "lowerarm_twist_02_r", "lowerarm_twist_01_r" } };
const FName Legs[2][3] = { { "thigh_l", "calf_l", "foot_l" }, { "thigh_r", "calf_r", "foot_r" } };
const FName Spines[5] = { "spine_01", "spine_02", "spine_03", "spine_04", "spine_05" };
const FName Tools[2] = { "ik_hand_l", "ik_hand_r" };
const FName Fingers[15][2] = {
	{ "index_01_l", "index_01_r" }, { "index_02_l", "index_02_r" }, { "index_03_l", "index_03_r" }, { "middle_01_l", "middle_01_r" }, { "middle_02_l", "middle_02_r" }, { "middle_03_l", "middle_03_r" },
	{ "ring_01_l", "ring_01_r" }, { "ring_02_l", "ring_02_r" }, { "ring_03_l", "ring_03_r" }, { "pinky_01_l", "pinky_01_r" }, { "pinky_02_l", "pinky_02_r" }, { "pinky_03_l", "pinky_03_r" },
	{ "thumb_01_l", "thumb_01_r" }, { "thumb_02_l", "thumb_02_r" }, { "thumb_03_l", "thumb_03_r" } };
}

/** Local pose and its component-space copy, kept in step while bones are turned. */
struct FSunreachBones
{
	using FBone = FCompactPoseBoneIndex;
	FCompactPose& Pose;
	TArray<FTransform, TInlineAllocator<160>> At;

	FSunreachBones(FCompactPose& P) : Pose(P) { At.SetNum(P.GetNumBones()); Solve(0); }
	void Solve(int32 From)
	{
		for (int32 N = From; N < At.Num(); ++N) // parents always come first
		{
			const FBone I(N), P = Pose.GetParentBoneIndex(I);
			At[N] = P.IsValid() ? Pose[I] * At[P.GetInt()] : Pose[I];
		}
	}
	FBone Find(FName Name) const
	{
		const FBoneContainer& B = Pose.GetBoneContainer();
		const int32 M = B.GetPoseBoneIndexForBoneName(Name);
		return M == INDEX_NONE ? FBone(INDEX_NONE) : B.MakeCompactPoseIndex(FMeshPoseBoneIndex(M));
	}
	const FTransform& Of(FBone I) const { return At[I.GetInt()]; }
	/** The same bone in the reference pose. */
	FTransform Rest(FBone I) const
	{
		FTransform T = FTransform::Identity;
		for (; I.IsValid(); I = Pose.GetParentBoneIndex(I)) T = T * Pose.GetRefPose(I);
		return T;
	}
	void Put(FBone I, const FTransform& T)
	{
		const FBone P = Pose.GetParentBoneIndex(I);
		Pose[I] = P.IsValid() ? T.GetRelativeTransform(At[P.GetInt()]) : T;
		Pose[I].NormalizeRotation();
		At[I.GetInt()] = T;
		Solve(I.GetInt() + 1);
	}
	/** Turns a bone towards a heading and takes everything below it along. */
	void Face(FBone I, const FQuat& Q, double W)
	{
		if (!I.IsValid() || W <= 0) return;
		FTransform T = Of(I);
		T.SetRotation(FQuat::Slerp(T.GetRotation(), Q, W).GetNormalized());
		Put(I, T);
	}
	FVector Fist(int32 S) const
	{
		const FTransform& H = Of(Find(SunreachPose::Arms[S][2]));
		return H.GetLocation() + SunreachPose::FistFrom(S, H.GetRotation());
	}

	/** Moves the hips and leaves both feet where they are. */
	void Hips(const FVector& By, const FQuat& Turn)
	{
		const FBone Pelvis = Find(TEXT("pelvis"));
		FBone Leg[2][3];
		FTransform Foot[2];
		FVector Knee[2];
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 J = 0; J < 3; ++J) Leg[S][J] = Find(SunreachPose::Legs[S][J]);
			if (!Pelvis.IsValid() || !Leg[S][0].IsValid() || !Leg[S][1].IsValid() || !Leg[S][2].IsValid()) return;
			Foot[S] = Of(Leg[S][2]);
			Knee[S] = Of(Leg[S][1]).GetLocation();
		}
		FTransform P = Of(Pelvis);
		P.AddToTranslation(By);
		P.SetRotation(Turn * P.GetRotation());
		Put(Pelvis, P);
		for (int32 S = 0; S < 2; ++S)
		{
			FTransform A = Of(Leg[S][0]), B = Of(Leg[S][1]), C = Of(Leg[S][2]);
			// The knees give over the toes. The foot's own heading says where those are.
			const FVector Toes = (Foot[S].GetRotation() * Rest(Leg[S][2]).GetRotation().Inverse()).RotateVector(SunreachPose::FwdAxis);
			AnimationCore::SolveTwoBoneIK(A, B, C, Knee[S] + Toes * 25, Foot[S].GetLocation(), false, 1.0, 1.0);
			C.SetRotation(Foot[S].GetRotation());
			Put(Leg[S][0], A);
			Put(Leg[S][1], B);
			Put(Leg[S][2], C);
		}
	}

	/** Closes a fist round a shaft at Palm, thumb along it. The elbow goes towards Pole and every bone rolls the way an arm does. */
	void Hold(int32 S, const FVector& Palm, const FVector& Shaft, const FVector& Pole)
	{
		using namespace SunreachPose;
		const FBone B[3] = { Find(Arms[S][0]), Find(Arms[S][1]), Find(Arms[S][2]) }, Blade = Find(Blades[S]);
		if (!B[0].IsValid() || !B[1].IsValid() || !B[2].IsValid() || !Blade.IsValid()) return;
		const FTransform R[3] = { Rest(B[0]), Rest(B[1]), Rest(B[2]) };
		const FVector Root = Of(B[0]).GetLocation(), Usual(0, 0.6, -0.8), Side = Pole.GetSafeNormal();
		const double L1 = FVector::Dist(R[0].GetLocation(), R[1].GetLocation()), L2 = FVector::Dist(R[1].GetLocation(), R[2].GetLocation());
		FVector Fore = (Palm - Root).GetSafeNormal(), Elbow = Root, Wrist = Palm;
		FQuat Hand = FQuat::Identity;
		for (int32 N = 0; N < 4; ++N)
		{
			// Knuckles as near to the line of the forearm as the shaft allows.
			const FVector Knuckles = Fore - Shaft * (Fore | Shaft) + (Usual - Shaft * (Usual | Shaft)) * 0.25;
			Hand = HandOn(S, Shaft, Knuckles.GetSafeNormal());
			Wrist = Palm - FistFrom(S, Hand);
			const FVector Line = (Wrist - Root).GetSafeNormal();
			const double Long = FMath::Clamp(FVector::Dist(Wrist, Root), 12., 0.985 * (L1 + L2)), X = (L1 * L1 + Long * Long - L2 * L2) / (2 * Long);
			Wrist = Root + Line * Long;
			Elbow = Root + Line * X + (Side - Line * (Side | Line)).GetSafeNormal() * FMath::Sqrt(FMath::Max(L1 * L1 - X * X, 0.));
			Fore = (Fore + (Wrist - Elbow).GetSafeNormal()).GetSafeNormal();
		}
		const FVector Hinge = ((Elbow - Root) ^ (Wrist - Elbow)).GetSafeNormal();
		const FVector HingeWas = ((R[1].GetLocation() - R[0].GetLocation()) ^ (R[2].GetLocation() - R[1].GetLocation())).GetSafeNormal();
		Face(B[0], Axes(Elbow - Root, Hinge) * Axes(R[1].GetLocation() - R[0].GetLocation(), HingeWas).Inverse() * R[0].GetRotation(), 1);
		Face(B[1], Axes(Wrist - Elbow, Hinge) * Axes(R[2].GetLocation() - R[1].GetLocation(), HingeWas).Inverse() * R[1].GetRotation(), 1);
		Face(B[2], Hand, 1);

		// The forearm and the upper arm each carry part of the turn, so the sleeve does not wring at the wrist.
		const FQuat Since[3] = { Of(B[0]).GetRotation() * R[0].GetRotation().Inverse(), Of(B[1]).GetRotation() * R[1].GetRotation().Inverse(), Of(B[2]).GetRotation() * R[2].GetRotation().Inverse() };
		const FQuat Shoulder = Of(Blade).GetRotation() * Rest(Blade).GetRotation().Inverse();
		const FVector Upper = (Elbow - Root).GetSafeNormal(), Lower = (Wrist - Elbow).GetSafeNormal();
		const double AtShoulder = TwistOf(Since[0] * Shoulder.Inverse(), Upper), Middle = S ? -UE_DOUBLE_HALF_PI : UE_DOUBLE_HALF_PI;
		const double AtWrist = Middle + FMath::UnwindRadians(TwistOf(Since[2] * Since[1].Inverse(), Lower) - Middle); // counted from the middle of what a hand can turn
		const double Angle[4] = { AtShoulder * -0.66, AtShoulder * -0.33, AtWrist * 0.34, AtWrist * 0.69 };
		for (int32 J = 0; J < 4; ++J)
		{
			const FBone I = Find(Twists[S][J]);
			if (!I.IsValid()) continue; // dropped at this level of detail
			FTransform T = Pose.GetRefPose(I) * Of(Pose.GetParentBoneIndex(I));
			T.SetRotation(FQuat(J < 2 ? Upper : Lower, Angle[J]) * T.GetRotation());
			Put(I, T);
		}
	}

	/** The tool hangs on the spare hand target, as the Seeker's weapons do. */
	void Carry(int32 S, const FVector& Shaft, const FVector& Top)
	{
		const FBone I = Find(SunreachPose::Tools[S]);
		if (I.IsValid()) Put(I, FTransform(SunreachPose::Axes(Shaft, Top), Fist(S)));
	}
};

void FSunreachProxy::PreUpdate(UAnimInstance* Instance, float Dt)
{
	FCalyxAnimProxy::PreUpdate(Instance, Dt); // takes up the clips and the time. It finds no Seeker and leaves the rest alone
	const ASunreachVisitor* Who = Cast<ASunreachVisitor>(Instance->GetOwningActor());
	if (!Who) return;
	Ask = Who->Ask();
	const FTransform& Mesh = Instance->GetSkelMeshComponent()->GetComponentTransform();
	const double Size = Ask.Size = FMath::Max(Mesh.GetScale3D().Z, 0.1);

	In = FCalyxPoseInput(); // no fight, no aim. A spear in the relaxed hand closes the right fist, and the arm is taken over below
	In.MeshToWorld = FTransform(Mesh.GetRotation(), Mesh.GetLocation() / Size);
	In.Velocity = Ask.Velocity / Size;
	In.ActorYaw = Ask.Yaw;
	In.bWish = Ask.bGo;
	In.WishYaw = Ask.bGo ? Ask.Velocity.Rotation().Yaw : Ask.Yaw;
	In.ViewYaw = Ask.Yaw + Ask.LookYaw;
	bAir = false;

	// As in FCalyxAnimProxy::PreUpdate, for feet in a world of another size.
	const double BodyZ = Mesh.GetLocation().Z, Down = FMath::Lerp(36., 58., FMath::Clamp(In.Velocity.Size2D() / 150., 0., 1.)) * Size;
	const auto Look = [&](const FVector2D& At, const FVector2D& Reach)
	{
		FFootGround G = CalyxFooting::Find(*Who, At * Size, Reach * Size, BodyZ, Down);
		G.At /= Size;
		G.Ahead /= Size;
		return G;
	};
	GroundNear = CalyxFooting::Nearness(*Who);
	for (FFootLock& F : Feet)
	{
		if (GroundNear <= 0 || !F.bProbe) { F.Under = FFootGround(); F.bSettled = false; continue; }
		if (F.bLocked && F.bSettled) continue;
		F.Under = Look(F.Probe, F.Reach);
		F.bSettled = F.bLocked;
	}
	if (Ask.bSmith || Staff.bNew) Staff.Floor = BodyZ / Size;
	else if (!Staff.bDown)
	{
		const FFootGround G = GroundNear > 0 ? Look(Staff.Probe, FVector2D::ZeroVector) : FFootGround();
		Staff.Floor = G.bHit ? G.Height(Staff.Probe) : BodyZ / Size;
	}
}

bool FSunreachProxy::Evaluate(FPoseContext& Output)
{
	const float Dt = Step; // the Seeker's pose uses it up
	Build = 1;             // girth goes on last, over the working hands as well
	FCalyxAnimProxy::Evaluate(Output);
	{
		FSunreachBones R(Output.Pose);
		const FCompactPoseBoneIndex Root(0);
		// The visible body turns a little after its capsule. Everything that belongs to the body follows that.
		const FQuat Body = R.Of(Root).GetRotation() * Output.Pose.GetRefPose(Root).GetRotation().Inverse();
		if (Ask.bSmith) Smith(R, Body);
		else Guard(R, Body, Dt);
	}
	Build = Ask.Build;
	Fill(Output.Pose);
	return true;
}

void FSunreachProxy::Smith(FSunreachBones& R, const FQuat& Body)
{
	using namespace SunreachMotion;
	using namespace SunreachPose;
	const FSmith Now = SmithAt(Ask.Clock);
	const double W = Now.Work, Easy = 1 - W, Breath = FMath::Sin(Ask.Clock * 1.7);
	const auto Way = [&Body](const FVector& V) { return Body.RotateVector(V); };
	const auto Aim = [](double Turn, double Rise) { return Turned(Turn) * Raised(Rise); };

	// ---- weight goes into the legs, and the back bends over its whole length
	const FQuat Tip = Body * Raised(HipPitch * W) * Body.Inverse();
	R.Hips(Way(FVector(1.5 * Easy, -HipBack * W, -HipDown * W - 1.5 * W * (1 - Now.Lift) - 0.6 * Easy)), Tip);
	const double Turn = 9 * W * Now.Lift - 3 * W + 12 * Easy * FMath::Clamp(Ask.LookYaw / 25.f, -1.f, 1.f);
	const double Bow = W * (BackPitch + 4.5 * Now.Lift) + Easy * (1.5 + 8 * Now.Stretch) + 0.7 * Breath;
	static const double Share[5] = { 0.16, 0.36, 0.6, 0.82, 1. };
	const auto Back = [&](double C) { return Body * Turned(Turn * C) * Raised(FMath::Lerp(HipPitch * W, Bow, C)); };
	for (int32 N = 0; N < 5; ++N)
	{
		const FCompactPoseBoneIndex I = R.Find(Spines[N]);
		if (I.IsValid()) R.Face(I, Back(Share[N]) * R.Rest(I).GetRotation(), 1);
	}
	// Eyes on the work, then out across the camp.
	const FQuat See = Body * Aim(FMath::Lerp(double(FMath::Clamp(Ask.LookYaw, -52.f, 52.f)), -2., W), FMath::Lerp(-3. + 7 * Now.Stretch, WorkNod, W));
	const FCompactPoseBoneIndex Neck = R.Find(TEXT("neck_01")), Head = R.Find(TEXT("head"));
	if (Neck.IsValid()) R.Face(Neck, FQuat::Slerp(Back(1), See, 0.45) * R.Rest(Neck).GetRotation(), 1);
	if (Head.IsValid()) R.Face(Head, See * R.Rest(Head).GetRotation(), 1);

	// ---- the work is a place in the world. The pose lives in a world of its own size
	const FVector Top = In.MeshToWorld.InverseTransformPosition(Ask.Work / Ask.Size);
	const double Aside = FMath::Sin(UE_DOUBLE_PI * W); // on the way between anvil and rest both hands go round the apron

	// Right: the hammer's face meets the top of the collar whenever Lift is 0.
	const FQuat Low = Body * Aim(BlowTurn, BlowLow), Swing = Body * Aim(BlowTurn, FMath::Lerp(BlowLow, BlowHigh, (double)Now.Lift));
	const FVector Landed = Top + Low.RotateVector(UpAxis * HammerFace - FwdAxis * HammerHead);
	const FVector Striking = Landed + Way(FVector(RaiseX, RaiseY, RaiseZ)) * Now.Lift;
	const FVector Hanging = Way(FVector(RestRX, RestRY, RestRZ + 0.5 * Breath + 2 * Now.Stretch));
	const FQuat Hammer = FQuat::Slerp(Body * Aim(RestRTurn, RestRPitch), Swing, W);
	R.Hold(1, FMath::Lerp(Hanging, Striking, W) + Way(FVector(-5, 9, 6)) * Aside, Hammer.RotateVector(FwdAxis), Way(FVector(-0.55, -0.6, -0.6)));
	R.Carry(1, Hammer.RotateVector(FwdAxis), Hammer.RotateVector(UpAxis));

	// Left: the tongs hold the collar's rim on the near side.
	const double Rim = FMath::DegreesToRadians(GripAt + 20 * Now.Shift), Round = 0.5 * (CollarIn + CollarOut);
	const FVector Grip = Top + Way(FVector(0, -FMath::Sin(Rim) * Round, FMath::Cos(Rim) * Round - CollarOut));
	const FVector Holding = Top + Way(FVector(TongX, TongY - 1.5 * Now.Shift, TongZ + 1.5 * Now.Shift));
	const FVector Reach = (Grip - Holding).GetSafeNormal();
	const FQuat Gripping = Axes(Reach, UpAxis), Lowered = Body * Aim(RestLTurn, RestLPitch);
	const FQuat Tongs = FQuat::Slerp(Axes(Lowered.RotateVector(FwdAxis), UpAxis), Gripping, W);
	const FVector Easier = Way(FVector(RestLX, RestLY, RestLZ + 0.5 * Breath + 2 * Now.Stretch));
	R.Hold(0, FMath::Lerp(Easier, Holding, W) + Way(FVector(4, 8, 5)) * Aside, Tongs.GetAxisX(), Way(FVector(0.6, -0.55, -0.6)));
	R.Carry(0, Tongs.GetAxisX(), Tongs.GetAxisZ());
	// The same bones on both hands turn the same way, so the closed right fist closes the left one.
	for (const auto& F : Fingers)
	{
		const FCompactPoseBoneIndex L = R.Find(F[0]), From = R.Find(F[1]);
		if (L.IsValid() && From.IsValid()) R.Pose[L].SetRotation(R.Pose[From].GetRotation());
	}
}

void FSunreachProxy::Guard(FSunreachBones& R, const FQuat& Body, float Dt)
{
	using namespace SunreachMotion;
	using namespace SunreachPose;
	// From the body's own frame, turned as the body is seen, to the world.
	const FTransform Frame = FTransform(Body) * In.MeshToWorld;
	const FVector Home(StaffX, StaffY, 0);
	const double Speed = In.Velocity.Size2D(), Rate = FMath::Max((double)Pace.X, 0.45);
	const bool bWalking = Ask.bGo && Speed > 25;
	FVector Along = Frame.InverseTransformVectorNoScale(In.Velocity);
	Along.Z = 0;
	const FVector Goal = Home + (bWalking ? Along.GetSafeNormal() * FMath::Min(StaffPlant / Rate * Speed, 46.) : FVector::ZeroVector); // as far ahead as it will be behind
	const double P = FMath::Frac(Report.Phase + 0.5) - 0.5; // 0 with the left foot under the body

	if (Staff.bNew || bMoved)
	{
		Staff = FSunreachStaff();
		Staff.bNew = false;
		Staff.Floor = In.MeshToWorld.GetLocation().Z;
		Staff.Foot = Frame.TransformPosition(Home);
		Staff.Foot.Z = Staff.Floor;
	}
	FVector Foot = Frame.InverseTransformPosition(Staff.Foot);
	if (Staff.bDown)
	{
		const FVector Off = Foot - Home;
		const bool bDue = bWalking ? FMath::Abs(P) > StaffPlant && Off.Y < 4 : Off.Size2D() > 24;
		if (bDue || Off.Y < -56 || FMath::Abs(Off.X) > 30 || Off.Y > 62)
		{
			Staff.bDown = false;
			Staff.From = Foot;
			Staff.Start = Staff.Foot.Z;
			Staff.T = 0;
			Staff.Span = bWalking ? FMath::Clamp(float(FMath::Frac(-StaffPlant - P) / Rate), 0.3f, 0.8f) : 0.45f;
		}
	}
	if (!Staff.bDown)
	{
		Staff.T = FMath::Min(Staff.T + Dt / Staff.Span, 1.f);
		// It leaves the ground from rest and comes down at rest, which seen from a walking body is backwards.
		const double T = Staff.T, T2 = T * T, T3 = T2 * T;
		const FVector Drift = -Along * Staff.Span;
		Foot = Staff.From * (2 * T3 - 3 * T2 + 1) + Drift * (T3 - 2 * T2 + T) + Goal * (3 * T2 - 2 * T3) + Drift * (T3 - T2);
		FVector World = Frame.TransformPosition(FVector(Foot.X, Foot.Y, 0));
		Staff.Probe = FVector2D(World);
		World.Z = FMath::Lerp(Staff.Start, Staff.Floor, Smooth(0., 1., T));
		Staff.Foot = World;
		if (Staff.T >= 1) { Staff.bDown = true; Staff.Foot.Z = Staff.Floor; }
		Foot = Frame.InverseTransformPosition(Staff.Foot) + UpAxis * (StaffLift * FMath::Square(FMath::Sin(UE_DOUBLE_PI * T)));
	}

	// The fist rides along a little and stands a staff's length above the tip.
	FVector Palm = FVector(StaffHandX, StaffHandY, 0) + (Foot - Home) * StaffFollow;
	Palm.Z = Foot.Z + FMath::Sqrt(FMath::Max(FMath::Square(StaffFoot) - FVector::DistSquared2D(Palm, Foot), 1.));
	Palm = Body.RotateVector(Palm);
	Foot = Body.RotateVector(Foot);
	R.Hold(1, Palm, (Palm - Foot).GetSafeNormal(), Body.RotateVector(FVector(-0.6, -0.55, -0.6)));
	R.Carry(1, (R.Fist(1) - Foot).GetSafeNormal(), Body.RotateVector(FwdAxis)); // the tip stays put even where the arm is too short
}
