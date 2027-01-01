#include "CalyxElements.h"
#include "Calyx.h"
#include "CalyxMachineData.h"

namespace
{
float EvalDecayedMeter(float Stored, double LastHitAt, double Now, double ActiveUntil)
{
	const FCalStatusTuning& Rules = CalyxMachines::Status();
	if (!FMath::IsFinite(Now) || (ActiveUntil > 0.0 && Now < ActiveUntil) || Stored <= 0.0f)
	{
		return 0.0f;
	}
	const double Elapsed = FMath::Max(0.0, Now - LastHitAt);
	const double DecayTime = FMath::Max(0.0, Elapsed - static_cast<double>(Rules.DecayGraceSec));
	const float Decayed = Stored - static_cast<float>(DecayTime) * Rules.DecayPerSec;
	return FMath::Clamp(Decayed, 0.0f, Rules.Threshold);
}

bool AddMeter(float& InOutStored, double& InOutLastHitAt, double& InOutActiveUntil, float Amount, float DurationSec, double Now)
{
	const FCalStatusTuning& Rules = CalyxMachines::Status();
	if (Amount <= 0.0f || (InOutActiveUntil > 0.0 && Now < InOutActiveUntil))
	{
		return false;
	}
	const float Current = EvalDecayedMeter(InOutStored, InOutLastHitAt, Now, InOutActiveUntil);
	const float Next = Current + Amount;
	InOutLastHitAt = Now;
	if (Next >= Rules.Threshold)
	{
		InOutStored = 0.0f;
		InOutActiveUntil = Now + static_cast<double>(DurationSec);
		return true;
	}
	InOutStored = Next;
	return false;
}
}

FCalElementResult FCalElements::Apply(ECalAction Skill, double Now, bool bShockCell, bool bFuel, bool bEmpowered, float FrostScale)
{
	FCalElementResult Result;
	if (!FMath::IsFinite(Now))
	{
		UE_LOG(LogCalyx, Warning, TEXT("FCalElements::Apply: non-finite timestamp; ignoring hit"));
		return Result;
	}
	if (!CalyxWeapons::IsValid(Skill))
	{
		UE_LOG(LogCalyx, Warning, TEXT("FCalElements::Apply: invalid ECalAction (%u); ignoring hit"), static_cast<uint32>(Skill));
		return Result;
	}

	const FCalStatusTuning& Rules = CalyxMachines::Status();

	if (Skill == ECalAction::Frost)
	{
		if (!IsBrittle(Now))
		{
			const float SafeFrost = (FMath::IsFinite(FrostScale) && FrostScale > 0.0f)
				? FMath::Clamp(FrostScale, 0.25f, 4.0f)
				: 1.0f;
			const float FrostAmount = FMath::IsNearlyEqual(SafeFrost, 1.0f, 1e-6f)
				? Rules.FrostPerArrow
				: Rules.FrostPerArrow * SafeFrost;
			Result.bAppliedBuildup = true;
			Result.bFrostTriggered = AddMeter(Frost, FrostLastHitAt, FrostUntil, FrostAmount, Rules.FrostDurationSec, Now);
		}
		return Result;
	}

	const bool bIsShockSkill = (Skill == ECalAction::Lunge) || (Skill == ECalAction::Slam && bEmpowered);
	if (bIsShockSkill)
	{
		if (!IsShocked(Now))
		{
			Result.bAppliedBuildup = true;
			if (bShockCell)
			{
				Shock = 0.0f;
				ShockLastHitAt = Now;
				ShockUntil = Now + static_cast<double>(Rules.ShockStunSec);
				Result.bShockTriggered = true;
				Result.bShockCellInstant = true;
				Result.StunDurationSec = Rules.ShockStunSec;
			}
			else
			{
				const float Amount = (Skill == ECalAction::Lunge) ? Rules.ShockPerLunge : Rules.ShockPerEmpoweredSlam;
				if (AddMeter(Shock, ShockLastHitAt, ShockUntil, Amount, Rules.ShockStunSec, Now))
				{
					Result.bShockTriggered = true;
					Result.StunDurationSec = Rules.ShockStunSec;
				}
			}
		}
		return Result;
	}

	if (Skill == ECalAction::Fire)
	{
		// Exposed fuel + Fire lights a one-shot 2s fuse even if Fire status is already active.
		if (bFuel && !bFuelConsumed && !bFuelFuseActive)
		{
			bFuelFuseActive = true;
			FuelDetonateAt = Now + static_cast<double>(Rules.FuelFuseSec);
			Result.bFuseLit = true;
		}
		if (!IsBurning(Now))
		{
			Result.bAppliedBuildup = true;
			Result.bFireTriggered = AddMeter(Fire, FireLastHitAt, FireUntil, Rules.FirePerArrow, Rules.FireDurationSec, Now);
		}
		return Result;
	}

	return Result;
}

bool FCalElements::TryConsumeFuelExplosion(double Now)
{
	if (!FMath::IsFinite(Now))
	{
		UE_LOG(LogCalyx, Warning, TEXT("FCalElements::TryConsumeFuelExplosion: non-finite timestamp; ignoring"));
		return false;
	}
	if (!bFuelFuseActive || bFuelConsumed || Now < FuelDetonateAt)
	{
		return false;
	}
	bFuelFuseActive = false;
	bFuelConsumed = true;
	FuelDetonateAt = 0.0;
	return true;
}

void FCalElements::Reset()
{
	*this = FCalElements{};
}

bool FCalElements::IsBrittle(double Now) const
{
	return FMath::IsFinite(Now) && FrostUntil > 0.0 && Now < FrostUntil;
}

bool FCalElements::IsShocked(double Now) const
{
	return FMath::IsFinite(Now) && ShockUntil > 0.0 && Now < ShockUntil;
}

bool FCalElements::IsBurning(double Now) const
{
	return FMath::IsFinite(Now) && FireUntil > 0.0 && Now < FireUntil;
}

bool FCalElements::IsFuelFuseLit(double Now) const
{
	return FMath::IsFinite(Now) && bFuelFuseActive && !bFuelConsumed && Now < FuelDetonateAt;
}

bool FCalElements::IsFuelReadyToDetonate(double Now) const
{
	return FMath::IsFinite(Now) && bFuelFuseActive && !bFuelConsumed && Now >= FuelDetonateAt;
}

float FCalElements::FrostBuildup01(double Now) const
{
	const float Threshold = CalyxMachines::Status().Threshold;
	return Threshold > 0.0f ? EvalDecayedMeter(Frost, FrostLastHitAt, Now, FrostUntil) / Threshold : 0.0f;
}

float FCalElements::ShockBuildup01(double Now) const
{
	const float Threshold = CalyxMachines::Status().Threshold;
	return Threshold > 0.0f ? EvalDecayedMeter(Shock, ShockLastHitAt, Now, ShockUntil) / Threshold : 0.0f;
}

float FCalElements::FireBuildup01(double Now) const
{
	const float Threshold = CalyxMachines::Status().Threshold;
	return Threshold > 0.0f ? EvalDecayedMeter(Fire, FireLastHitAt, Now, FireUntil) / Threshold : 0.0f;
}

float FCalElements::FrostRemainingSec(double Now) const
{
	return IsBrittle(Now) ? static_cast<float>(FrostUntil - Now) : 0.0f;
}

float FCalElements::ShockRemainingSec(double Now) const
{
	return IsShocked(Now) ? static_cast<float>(ShockUntil - Now) : 0.0f;
}

float FCalElements::FireRemainingSec(double Now) const
{
	return IsBurning(Now) ? static_cast<float>(FireUntil - Now) : 0.0f;
}

float FCalElements::FuelFuseRemainingSec(double Now) const
{
	return IsFuelFuseLit(Now) ? static_cast<float>(FuelDetonateAt - Now) : 0.0f;
}

float FCalElements::DamageMultiplier(double Now) const
{
	return IsBrittle(Now) ? CalyxMachines::Status().FrostDamageMultiplier : 1.0f;
}
