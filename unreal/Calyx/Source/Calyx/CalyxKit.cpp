#include "CalyxKit.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Calyx.h"
#include "Misc/App.h"
#include "UObject/StrongObjectPtr.h"

namespace CalyxKits
{
struct FPlace { ECalyxWeapon Weapon; const TCHAR* Name; };
const FPlace Places[] = { { ECalyxWeapon::Spear, TEXT("Spear") }, { ECalyxWeapon::Bow, TEXT("Bow") }, { ECalyxWeapon::Maul, TEXT("Maul") }, { ECalyxWeapon::Pulse, TEXT("Pulse") }, { ECalyxWeapon::Mender, TEXT("Mender") } };
TStrongObjectPtr<UCalyxKit> Loaded[UE_ARRAY_COUNT(Places)];
}

bool UCalyxKit::IsReady() const
{
	if (!Clips.Num() || Clips.Contains(nullptr) || !Clips.IsValidIndex(Load) || LoadAt.Num() != 11) return false;
	if (Shafts.Num() && (Shafts.Num() != Clips.Num() || ShaftLength < 10)) return false;
	for (const FCalKitShaft& S : Shafts) if (S.Turn.Num() < 2 || S.Right.Num() != S.Turn.Num() || S.Left.Num() != S.Turn.Num() || S.OnRight.Num() != S.Turn.Num() || S.OnLeft.Num() != S.Turn.Num()) return false;
	if (IsNatural() && Grips.Num() != Clips.Num()) return false;
	for (const FCalKitGrip& G : Grips) if (!G.Turn.Num() || G.DownLeft.Num() != G.Turn.Num() || G.DownRight.Num() != G.Turn.Num()) return false;
	for (const FCalKitMove& M : Moves) if (!Clips.IsValidIndex(M.Clip) || (IsNatural() ? M.End <= M.Begin : M.Keys.Num() < 2)) return false;
	return true;
}

const FCalKitMove* UCalyxKit::Find(ECalAction Action, bool bOther) const
{
	const FCalKitMove* Move = Moves.FindByPredicate([Action, bOther](const FCalKitMove& M) { return M.Action == (int32)Action && M.bOther == bOther; });
	return Move || !bOther ? Move : Find(Action);
}

void UCalyxKit::Preload()
{
	check(IsInGameThread());
	static bool bAsked = false;
	if (bAsked || IsRunningDedicatedServer() || !FApp::CanEverRender()) return;
	bAsked = true;
	for (int32 N = 0; N < UE_ARRAY_COUNT(CalyxKits::Places); ++N)
	{
		const FString Name = FString::Printf(TEXT("DA_Kit_%s"), CalyxKits::Places[N].Name), Path = FString::Printf(TEXT("/Game/Hunt/LocalKits/%s/%s"), CalyxKits::Places[N].Name, *Name);
		if (!FPackageName::DoesPackageExist(Path))
		{
			UE_LOG(LogCalyx, Display, TEXT("Kit: no recorded motion for the %s here, so it keeps the drawn poses. See scripts/kit_import.py"), CalyxKits::Places[N].Name);
			continue;
		}
		LoadPackageAsync(Path, FLoadPackageAsyncDelegate::CreateLambda([N, Name](const FName&, UPackage* Package, EAsyncLoadingResult::Type)
		{
			UCalyxKit* Kit = Package ? FindObject<UCalyxKit>(Package, *Name) : nullptr;
			if (!Kit || !Kit->IsReady())
			{
				UE_LOG(LogCalyx, Warning, TEXT("Kit: the recorded motion for the %s did not load, so it keeps the drawn poses. Run scripts/kit_import.py again"), CalyxKits::Places[N].Name);
				return;
			}
			CalyxKits::Loaded[N].Reset(Kit);
			UE_LOG(LogCalyx, Display, TEXT("Kit: %d recorded clips for the %s, %d actions"), Kit->Clips.Num(), CalyxKits::Places[N].Name, Kit->Moves.Num());
		}));
	}
}

const UCalyxKit* UCalyxKit::Get(ECalyxWeapon Weapon)
{
	Preload();
	for (int32 N = 0; N < UE_ARRAY_COUNT(CalyxKits::Places); ++N) if (CalyxKits::Places[N].Weapon == Weapon) return CalyxKits::Loaded[N].Get();
	return nullptr;
}

void FCalKitPlayer::Sample(const UCalyxKit& Kit, int32 Clip, float Time, FPoseContext& Output, float Dt)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FCompactPoseBoneIndex Root(0);
	const UAnimSequence* Seq = Kit.Clips[Clip];
	const double Long = Seq->GetPlayLength();
	auto Take = [&](FPoseContext& To, double At)
	{
		To.ResetToRefPose();
		FAnimationPoseData Data(To);
		Seq->GetAnimationPose(Data, FAnimExtractContext(FMath::Clamp(At, 0., Long - 1e-3), false, {}, false));
		To.Pose[Root] = Bones.GetRefPoseTransform(Root); // movement belongs to the capsule
		To.Pose.NormalizeRotations();
	};
	Take(Output, Time);
	// The same clip that starts over, or is taken up somewhere else, is a new one as well.
	const double Gone = Time - LastTime;
	const bool bNew = Clip != Last || Gone < -0.12 - 2 * Dt || Gone > 0.12 + 4 * Dt;
	const double Rate = bNew || Dt < 1e-4f ? 1. : 0.;
	Inertia.Apply(Output, bNew && Last != INDEX_NONE, 0.06f, Dt, [&](FPoseContext& Was, double Look) { Take(Was, Time - Look * Rate); });
	bChanged = bNew && Last != INDEX_NONE;
	Last = Clip;
	LastTime = Time;
}

void FCalKitPlayer::Hold(const UCalyxKit& Kit, FCalKitPose& Out, float Dt)
{
	const FCalKitShaft& S = Kit.Shafts[Last];
	const float At = FMath::Clamp(LastTime * 60, 0.f, S.Turn.Num() - 1.001f);
	const int32 N = FMath::FloorToInt(At);
	const double F = At - N;
	const FQuat Turn = FQuat::Slerp(S.Turn[N], S.Turn[N + 1], F);
	const TArray<double>* const Rows[4] = { &S.Left, &S.Right, &S.OnLeft, &S.OnRight };
	float Is[4];
	for (int32 I = 0; I < 4; ++I) Is[I] = (float)FMath::Lerp((*Rows[I])[N], (*Rows[I])[N + 1], F);
	if (bChanged)
	{
		Since = 0;
		OffShaft = WasShaft * Turn.Inverse();
		for (int32 I = 0; I < 4; ++I) Off[I] = Was[I] - Is[I];
	}
	// Dies away as the body's own rest of that clip does.
	Since += Dt;
	const float K = Since * 28, Left = Since < 1 ? (1 + K) * FMath::Exp(-K) : 0.f;
	WasShaft = Out.Shaft = FQuat::Slerp(FQuat::Identity, OffShaft, Left) * Turn;
	for (int32 I = 0; I < 4; ++I) Was[I] = Is[I] + Off[I] * Left;
	for (int32 I = 0; I < 2; ++I)
	{
		Out.Along[I] = Was[I];
		Out.On[I] = FMath::Clamp(Was[2 + I], 0.f, 1.f);
	}
}

void CalyxKits::Take(const UAnimSequence& Clip, double At, float Turn, FPoseContext& Out)
{
	Out.ResetToRefPose();
	FAnimationPoseData Data(Out);
	Clip.GetAnimationPose(Data, FAnimExtractContext(FMath::Clamp(At, 0., Clip.GetPlayLength() - 1e-3), false, {}, false));
	const FCompactPoseBoneIndex Root(0);
	const FTransform Rest = Out.Pose.GetBoneContainer().GetRefPoseTransform(Root);
	// The root stays the capsule's. Its turn goes to everything that hangs on it.
	const FQuat Turned = Rest.GetRotation().Inverse() * FQuat(FVector::UpVector, FMath::DegreesToRadians(Turn)) * Out.Pose[Root].GetRotation();
	Out.Pose[Root] = Rest;
	for (const FCompactPoseBoneIndex B : Out.Pose.ForEachBoneIndex()) if (B.GetInt() && Out.Pose.GetParentBoneIndex(B) == Root) Out.Pose[B] = Out.Pose[B] * FTransform(Turned);
	Out.Pose.NormalizeRotations();
}

void FCalBlowPlayer::Lay(FPoseContext& Output, const FCalBlowNow& Now, float Dt)
{
	enum : uint8 { Other, Spine, Above = Spine + 5, Finger };
	static const float Share[5] = { 0.35f, 0.6f, 0.82f, 1.f, 1.f }; // as in SampleKit: on the move each part of the back is nearer to the clip than the one below
	static const float Bend[5] = { 0.12f, 0.28f, 0.48f, 0.72f, 1.f };
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 Num = Output.Pose.GetNumBones();
	auto Find = [&](const TCHAR* Name) { const int32 M = Bones.GetPoseBoneIndexForBoneName(Name); return M == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(M)).GetInt(); };
	const int32 Hand = Find(TEXT("hand_r")), Hang = Find(TEXT("ik_hand_r"));
	if (Hand == INDEX_NONE || Hang == INDEX_NONE) return;
	if (Part.Num() != Num || PartOf != Bones.GetSerialNumber())
	{
		PartOf = Bones.GetSerialNumber();
		Part.Init(Other, Num);
		for (const FCompactPoseBoneIndex B : Output.Pose.ForEachBoneIndex())
		{
			const FCompactPoseBoneIndex Parent = Output.Pose.GetParentBoneIndex(B);
			const FString Name = Bones.GetReferenceSkeleton().GetBoneName(Bones.MakeMeshPoseIndex(B).GetInt()).ToString();
			uint8& Is = Part[B.GetInt()];
			if (Name.Len() == 8 && Name.StartsWith(TEXT("spine_0")) && Name[7] >= TEXT('1') && Name[7] <= TEXT('5')) Is = Spine + (Name[7] - TEXT('1'));
			// Her right fist stays closed round the shaft.
			else if (Name.EndsWith(TEXT("_r")) && (Name.StartsWith(TEXT("index_")) || Name.StartsWith(TEXT("middle_")) || Name.StartsWith(TEXT("ring_")) || Name.StartsWith(TEXT("pinky_")) || Name.StartsWith(TEXT("thumb_")))) Is = Finger;
			else if (Parent.IsValid() && Part[Parent.GetInt()] != Other) Is = Above;
		}
	}
	auto Solve = [&](const FCompactPose& P, TArray<FTransform>& Out)
	{
		Out.SetNum(Num, EAllowShrinking::No);
		for (const FCompactPoseBoneIndex B : P.ForEachBoneIndex())
		{
			const FCompactPoseBoneIndex Parent = P.GetParentBoneIndex(B);
			Out[B.GetInt()] = Parent.IsValid() ? P[B] * Out[Parent.GetInt()] : P[B];
		}
	};
	const bool bPlays = Now.Clip != nullptr, bNew = bPlays != bWas || (bPlays && Now.Serial != Last);
	FPoseContext Own(Output);
	Own = Output;
	Solve(Own.Pose, OwnAt);
	if (bPlays)
	{
		// The whole clip is turned, never bent, so that the point comes down on the line she aims along wherever her own hips are.
		float To = Now.Turn;
		const double Reach = Now.Point.Size2D();
		if (const int32 Hips = Find(TEXT("pelvis")); Reach > 1 && Hips != INDEX_NONE)
		{
			const FVector At = FQuat(FVector::UpVector, FMath::DegreesToRadians(-Now.Aim)).RotateVector(OwnAt[Hips].GetLocation() + Now.Shift);
			const double Moving = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(At.X / Reach, -0.5, 0.5)) + FMath::Atan2(Now.Point.X, Now.Point.Y));
			To = FMath::Lerp((float)Moving, Now.Turn, Now.Stand) + Now.Aim;
		}
		Turn = bNew ? To : FMath::Lerp(Turn, To, 1 - FMath::Exp(-25 * Dt)); // softly
	}
	auto Compose = [&](FPoseContext& To, double At)
	{
		To = Own;
		if (!bPlays) return;
		FPoseContext Clip(Output);
		CalyxKits::Take(*Now.Clip, At, Turn, Clip);
		Clip.Pose[FCompactPoseBoneIndex(0)] = Own.Pose[FCompactPoseBoneIndex(0)];
		Solve(Clip.Pose, ClipAt);
		NewAt.SetNum(Num, EAllowShrinking::No);
		for (const FCompactPoseBoneIndex B : To.Pose.ForEachBoneIndex())
		{
			const int32 N = B.GetInt();
			FTransform& Is = To.Pose[B];
			if (!N) { NewAt[N] = Is; continue; }
			const FTransform& Parent = NewAt[To.Pose.GetParentBoneIndex(B).GetInt()];
			if (Part[N] == Other) Is.Blend(Own.Pose[B], Clip.Pose[B], Now.Legs);
			else if (Part[N] == Above) Is = Clip.Pose[B];
			else if (Part[N] != Finger)
			{
				const int32 S = Part[N] - Spine;
				const FQuat Turn = FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Now.Look * Bend[S])) * FQuat::Slerp(OwnAt[N].GetRotation(), ClipAt[N].GetRotation(), FMath::Lerp(Share[S], 1.f, Now.Stand));
				if (Now.Legs > 0) Is.Blend(Own.Pose[B], Clip.Pose[B], Now.Legs);
				Is.SetRotation(Parent.GetRotation().Inverse() * Turn);
			}
			Is.NormalizeRotation();
			NewAt[N] = Is * Parent;
		}
	};
	FPoseContext Made(Output);
	Compose(Made, Now.Time);
	bWas = bPlays;
	Last = Now.Serial;
	Inertia.Apply(Made, bNew, Now.HalfLife, Dt, [&](FPoseContext& Was, double Look) { Compose(Was, Now.Time - Look); });
	if (Now.Legs <= 0) for (const FCompactPoseBoneIndex B : Made.Pose.ForEachBoneIndex()) if (Part[B.GetInt()] == Other) Made.Pose[B] = Own.Pose[B]; // her own feet are where the ground wants them
	Output = Made;

	// The weapon sits in the fist as the recorded one did.
	if (!bPlays && Held <= 0) return;
	if (bPlays)
	{
		if (Held < 0.01f) GripOff = FQuat::Identity;
		else if (bNew) GripOff = Grip * Now.Grip.Inverse();
		GripOff = FQuat::Slerp(GripOff, FQuat::Identity, 1 - FMath::Exp(-25 * Dt));
		Grip = GripOff * Now.Grip;
	}
	Held = FMath::FInterpConstantTo(Held, bPlays ? 1.f : 0.f, Dt, bPlays ? 9.f : 5.f);
	Solve(Output.Pose, NewAt);
	FTransform Rel = OwnAt[Hang].GetRelativeTransform(OwnAt[Hand]);
	const float W = FMath::SmoothStep(0.f, 1.f, Held);
	Rel.SetRotation(FQuat::Slerp(Rel.GetRotation(), Grip, W));
	Rel.SetLocation(FMath::Lerp(Rel.GetLocation(), FVector(-8.5, 3, 0), (double)W)); // the middle of a closed right fist
	const FCompactPoseBoneIndex I(Hang);
	Output.Pose[I] = (Rel * NewAt[Hand]).GetRelativeTransform(NewAt[Output.Pose.GetParentBoneIndex(I).GetInt()]);
	Output.Pose[I].NormalizeRotation();
}
