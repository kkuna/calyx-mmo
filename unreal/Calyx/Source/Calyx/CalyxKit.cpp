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
	for (const FCalKitMove& M : Moves) if (!Clips.IsValidIndex(M.Clip) || M.Keys.Num() < 2) return false;
	return true;
}

const FCalKitMove* UCalyxKit::Find(ECalAction Action) const
{
	return Moves.FindByPredicate([Action](const FCalKitMove& M) { return M.Action == (int32)Action; });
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
	Last = Clip;
	LastTime = Time;
}
