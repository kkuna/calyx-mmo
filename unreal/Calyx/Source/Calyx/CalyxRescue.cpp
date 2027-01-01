#include "CalyxRescue.h"

namespace CalyxRescue
{
FVector FoundryAlcoveCenter()
{
	return FVector(
		FoundryCenter.X + FoundryAlcoveOffset.X,
		FoundryCenter.Y + FoundryAlcoveOffset.Y,
		FoundryFloorZ);
}

bool IsInFoundry2D(const FVector2D& XY)
{
	const FVector2D Center2D(FoundryCenter.X, FoundryCenter.Y);
	const double MaxDistSq = FMath::Square(static_cast<double>(FoundryRadiusCm));
	return FVector2D::DistSquared(XY, Center2D) <= MaxDistSq;
}

bool IsInFoundry(const FVector& Location)
{
	if (FMath::Abs(Location.Z - static_cast<double>(FoundryFloorZ)) > static_cast<double>(FoundryVerticalMarginCm))
	{
		return false;
	}
	return IsInFoundry2D(FVector2D(Location.X, Location.Y));
}

float MaxSpawnRadiusFromCenter(float CapsuleRadiusCm)
{
	const float SafeCapsuleR = FMath::Max(0.0f, CapsuleRadiusCm);
	return FMath::Max(0.0f, FoundryRadiusCm - SafeCapsuleR - FoundrySpawnWallMarginCm);
}

bool IsInsideFoundrySpawnDisk(const FVector2D& XY, float CapsuleRadiusCm)
{
	const FVector2D Center2D(FoundryCenter.X, FoundryCenter.Y);
	const double MaxR = static_cast<double>(MaxSpawnRadiusFromCenter(CapsuleRadiusCm));
	return FVector2D::DistSquared(XY, Center2D) <= MaxR * MaxR;
}

FVector2D ClampToFoundrySpawnDisk(const FVector2D& XY, float CapsuleRadiusCm)
{
	const FVector2D Center2D(FoundryCenter.X, FoundryCenter.Y);
	const FVector2D Offset = XY - Center2D;
	const double MaxR = static_cast<double>(MaxSpawnRadiusFromCenter(CapsuleRadiusCm));
	const double DistSq = Offset.SizeSquared();
	if (DistSq <= MaxR * MaxR || DistSq <= KINDA_SMALL_NUMBER)
	{
		return XY;
	}
	return Center2D + Offset * (MaxR / FMath::Sqrt(DistSq));
}

bool IsInReviveRange(const FVector& RescuerLocation, const FVector& DownedLocation)
{
	const FVector Delta = RescuerLocation - DownedLocation;
	if (FMath::Abs(Delta.Z) > static_cast<double>(ReviveMaxVerticalDeltaCm))
	{
		return false;
	}
	const double MaxRangeSq = FMath::Square(static_cast<double>(ReviveRangeCm));
	return Delta.SizeSquared2D() <= MaxRangeSq;
}

FRotator FacingFoundryCenter(const FVector& FromLocation)
{
	FVector ToCenter = FoundryCenter - FromLocation;
	ToCenter.Z = 0.0;
	if (!ToCenter.Normalize())
	{
		return FRotator::ZeroRotator;
	}
	FRotator Rot = ToCenter.Rotation();
	Rot.Pitch = 0.0f;
	Rot.Roll = 0.0f;
	return Rot;
}

int32 ComputeRevivedHp(int32 MaxHp)
{
	if (MaxHp <= 0)
	{
		return 0;
	}
	return FMath::Clamp(FMath::RoundToInt(static_cast<float>(MaxHp) * RevivedHpFraction), 1, MaxHp);
}

void BuildFoundrySafeSpawnCandidates(uint8 Seat, float CapsuleRadiusCm, TArray<FVector2D>& OutCandidates)
{
	OutCandidates.Reset();

	const FVector2D Alcove2D(
		FoundryCenter.X + FoundryAlcoveOffset.X,
		FoundryCenter.Y + FoundryAlcoveOffset.Y);

	// 20-seat non-overlapping alcove formation (4 rows x 5 columns, 135 cm pitch).
	// Worst-case offset (-135, +-270) sits at r ~= 2390 cm from FoundryCenter, well inside 2900 cm.
	static constexpr double RowOffsetsX[4] = { 0.0, 135.0, -135.0, 270.0 };
	static constexpr double ColOffsetsY[5] = { 0.0, 135.0, -135.0, 270.0, -270.0 };
	constexpr int32 SlotCount = 20;
	const int32 StartSlot = static_cast<int32>(Seat) % SlotCount;

	OutCandidates.Reserve(SlotCount + 33);

	auto PushIfSafe = [&](const FVector2D& Point)
	{
		if (IsInsideFoundrySpawnDisk(Point, CapsuleRadiusCm))
		{
			OutCandidates.Add(Point);
		}
	};

	for (int32 Step = 0; Step < SlotCount; ++Step)
	{
		const int32 Index = (StartSlot + Step) % SlotCount;
		const int32 Row = Index / 5;
		const int32 Col = Index % 5;
		PushIfSafe(Alcove2D + FVector2D(RowOffsetsX[Row], ColOffsetsY[Col]));
	}

	// Expanding radial fallback rings around the alcove (biased inward toward Foundry center first).
	static constexpr double RingRadii[3] = { 180.0, 340.0, 500.0 };
	constexpr int32 RingSamples = 10;
	for (double Radius : RingRadii)
	{
		for (int32 I = 0; I < RingSamples; ++I)
		{
			const double Angle = (static_cast<double>((I + StartSlot) % RingSamples) / static_cast<double>(RingSamples)) * UE_TWO_PI;
			PushIfSafe(Alcove2D + FVector2D(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius));
		}
	}

	// Final guaranteed clamped alcove point.
	OutCandidates.Add(ClampToFoundrySpawnDisk(Alcove2D, CapsuleRadiusCm));
}

FVector2D SelectFoundrySafeSpawn2D(
	uint8 Seat,
	float CapsuleRadiusCm,
	TConstArrayView<FVector2D> OccupiedPawns,
	TFunctionRef<bool(const FVector2D&)> IsWorldClear)
{
	TArray<FVector2D> Candidates;
	BuildFoundrySafeSpawnCandidates(Seat, CapsuleRadiusCm, Candidates);

	const double MinPawnSep = static_cast<double>(2.0f * FMath::Max(0.0f, CapsuleRadiusCm) + SpawnPawnClearanceCm);
	const double MinPawnSepSq = MinPawnSep * MinPawnSep;

	auto IsClearOfPawns = [&](const FVector2D& Point) -> bool
	{
		for (const FVector2D& Other : OccupiedPawns)
		{
			if (FVector2D::DistSquared(Point, Other) < MinPawnSepSq)
			{
				return false;
			}
		}
		return true;
	};

	// Pass 1: Clear of both world solids and other players.
	for (const FVector2D& Candidate : Candidates)
	{
		if (IsClearOfPawns(Candidate) && IsWorldClear(Candidate))
		{
			return Candidate;
		}
	}

	// Pass 2: Clear of world solids even if alcove is crowded.
	for (const FVector2D& Candidate : Candidates)
	{
		if (IsWorldClear(Candidate))
		{
			return Candidate;
		}
	}

	// Fallback: Primary seat slot clamped strictly inside Foundry spawn disk.
	return Candidates.Num() > 0
		? Candidates[0]
		: ClampToFoundrySpawnDisk(
			FVector2D(FoundryCenter.X + FoundryAlcoveOffset.X, FoundryCenter.Y + FoundryAlcoveOffset.Y),
			CapsuleRadiusCm);
}

bool IsViableFoundryAlly(bool bSameActor, bool bInFoundry, bool bAlive, bool bConnected, bool bAway)
{
	return !bSameActor && bInFoundry && bAlive && bConnected && !bAway;
}

namespace
{
ECalRescueBlockReason ValidateSharedReviveRules(const FCalRescuerEligibility& Check)
{
	if (Check.bSameActor)
	{
		return ECalRescueBlockReason::Self;
	}
	if (!Check.bRescuerInFoundry || !Check.bTargetInFoundry)
	{
		return ECalRescueBlockReason::OutsideFoundry;
	}
	if (!Check.bRescuerAlive)
	{
		return ECalRescueBlockReason::RescuerDowned;
	}
	if (!Check.bRescuerConnected || Check.bRescuerAway)
	{
		return ECalRescueBlockReason::RescuerDisconnectedOrAway;
	}
	if (!Check.bTargetDowned)
	{
		return ECalRescueBlockReason::TargetNotDowned;
	}
	if (!Check.bTargetConnected || Check.bTargetAway)
	{
		return ECalRescueBlockReason::TargetDisconnectedOrAway;
	}
	if (Check.bRescuerDodging)
	{
		return ECalRescueBlockReason::RescuerDodging;
	}
	if (Check.bRescuerInCombat)
	{
		return ECalRescueBlockReason::RescuerInCombat;
	}
	if (!Check.bInRange)
	{
		return ECalRescueBlockReason::OutOfRange;
	}
	if (!Check.bHasLineOfSight)
	{
		return ECalRescueBlockReason::NoLineOfSight;
	}
	return ECalRescueBlockReason::None;
}
}

ECalRescueBlockReason ValidateStartRevive(const FCalRescuerEligibility& Check)
{
	if (Check.bSameActor)
	{
		return ECalRescueBlockReason::Self;
	}
	if (Check.bRescuerAlreadyRescuing)
	{
		return ECalRescueBlockReason::RescuerAlreadyRescuing;
	}
	if (Check.bTargetAlreadyBeingRevived)
	{
		return ECalRescueBlockReason::TargetAlreadyBeingRevived;
	}
	return ValidateSharedReviveRules(Check);
}

ECalRescueBlockReason ValidateContinueRevive(const FCalRescuerEligibility& Check)
{
	return ValidateSharedReviveRules(Check);
}

const TCHAR* BlockReasonName(ECalRescueBlockReason Reason)
{
	switch (Reason)
	{
	case ECalRescueBlockReason::None: return TEXT("none");
	case ECalRescueBlockReason::Self: return TEXT("self");
	case ECalRescueBlockReason::OutsideFoundry: return TEXT("outside_foundry");
	case ECalRescueBlockReason::RescuerDowned: return TEXT("rescuer_downed");
	case ECalRescueBlockReason::RescuerDisconnectedOrAway: return TEXT("rescuer_away");
	case ECalRescueBlockReason::RescuerAlreadyRescuing: return TEXT("rescuer_busy");
	case ECalRescueBlockReason::RescuerDodging: return TEXT("dodge");
	case ECalRescueBlockReason::RescuerInCombat: return TEXT("combat");
	case ECalRescueBlockReason::TargetNotDowned: return TEXT("target_not_downed");
	case ECalRescueBlockReason::TargetDisconnectedOrAway: return TEXT("target_away");
	case ECalRescueBlockReason::TargetAlreadyBeingRevived: return TEXT("duplicate");
	case ECalRescueBlockReason::OutOfRange: return TEXT("range");
	case ECalRescueBlockReason::NoLineOfSight: return TEXT("los");
	default: return TEXT("unknown");
	}
}

bool ComputeAcceleratedDownEnd(
	bool bDowned,
	double CurrentDownEnd,
	double Now,
	bool bHasViableAllyInFoundry,
	double& OutNewDownEnd)
{
	OutNewDownEnd = CurrentDownEnd;
	if (!bDowned || bHasViableAllyInFoundry)
	{
		return false;
	}
	const double AcceleratedEnd = Now + static_cast<double>(WipeDownedDurationSec);
	if (AcceleratedEnd + TimeEpsilon < CurrentDownEnd)
	{
		OutNewDownEnd = AcceleratedEnd;
		return true;
	}
	return false;
}

ECalDownedStepOutcome EvaluateDownedStep(
	const FCalRescueTiming& State,
	double Now,
	bool bOwnerInFoundry,
	bool bHasRescuer,
	ECalRescueBlockReason ReviveMaintainResult,
	bool bHasViableAllyInFoundry,
	double& InOutDownEndTime,
	bool& bOutDownEndChanged)
{
	bOutDownEndChanged = false;
	if (!State.bDowned)
	{
		return ECalDownedStepOutcome::None;
	}
	if (!bOwnerInFoundry)
	{
		return ECalDownedStepOutcome::LeftFoundryFallbackRespawn;
	}

	const bool bChannelValid = bHasRescuer && State.bReviveActive && ReviveMaintainResult == ECalRescueBlockReason::None;
	if (bChannelValid && (Now + TimeEpsilon >= State.ReviveEndTime))
	{
		return ECalDownedStepOutcome::CompleteRevive;
	}

	double AcceleratedEnd = InOutDownEndTime;
	if (ComputeAcceleratedDownEnd(true, InOutDownEndTime, Now, bHasViableAllyInFoundry, AcceleratedEnd))
	{
		InOutDownEndTime = AcceleratedEnd;
		bOutDownEndChanged = true;
	}

	if (Now + TimeEpsilon >= InOutDownEndTime)
	{
		return ECalDownedStepOutcome::ExpireSafeRespawn;
	}

	if (bHasRescuer && !bChannelValid)
	{
		return ECalDownedStepOutcome::CancelReviveOnly;
	}

	return ECalDownedStepOutcome::StayDowned;
}

float DownDurationSeconds(bool bDowned, double DownStart, double DownEnd)
{
	if (!bDowned || DownEnd <= DownStart)
	{
		return 0.0f;
	}
	return FMath::Max(0.0f, static_cast<float>(DownEnd - DownStart));
}

float DownSecondsLeft(bool bDowned, double DownEnd, double Now)
{
	if (!bDowned || DownEnd <= InactiveTime + 1.0)
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>(DownEnd - Now), 0.0f, DownedDurationSec);
}

float DownProgress01(bool bDowned, double DownStart, double DownEnd, double Now)
{
	const float Duration = DownDurationSeconds(bDowned, DownStart, DownEnd);
	if (Duration <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - DownStart) / static_cast<double>(Duration)), 0.0f, 1.0f);
}

float ReviveProgress01(bool bHasActiveRevive, double ReviveStart, double ReviveEnd, double Now)
{
	if (!bHasActiveRevive || ReviveEnd <= ReviveStart)
	{
		return 0.0f;
	}
	const double Duration = ReviveEnd - ReviveStart;
	return FMath::Clamp(static_cast<float>((Now - ReviveStart) / Duration), 0.0f, 1.0f);
}

float ReviveSecondsLeft(bool bHasActiveRevive, double ReviveEnd, double Now)
{
	if (!bHasActiveRevive || ReviveEnd <= InactiveTime + 1.0)
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>(ReviveEnd - Now), 0.0f, ReviveChannelDurationSec);
}
}
