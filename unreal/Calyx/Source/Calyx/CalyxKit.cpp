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
	for (const FCalKitMove& M : Moves) if (!Clips.IsValidIndex(M.Clip) || M.Keys.Num() < 2) return false;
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
