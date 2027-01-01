#include "CalyxSupportComponent.h"

#include "BellowBull.h"
#include "BellowBullRules.h"
#include "Calyx.h"
#include "CalyxCharacter.h"
#include "CalyxCombatStats.h"
#include "CalyxRescue.h"
#include "CalyxRoleRules.h"
#include "CalyxSocial.h"
#include "CalyxThreat.h"
#include "CalyxTrainingDummy.h"
#include "CalyxWorld.h"
#include "HuntPlayerComponent.h"
#include "ReachMachine.h"
#include "ScrapHound.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"

namespace
{
	constexpr int32 MaxSupportReceipts = 24;
	constexpr int32 MaxSupportLosSkips = 8;

	bool IsMachineBlockerIgnoredForSupportLOS(const AActor* Actor)
	{
		return Actor != nullptr
			&& (Actor->IsA<ABellowBull>()
				|| Actor->IsA<AReachMachine>()
				|| Actor->IsA<AScrapHound>()
				|| Actor->IsA<ACalyxTrainingDummy>());
	}

	ECalSupportEnemyKind IdentifyEnemyKind(const AActor* InstigatorActor)
	{
		if (!IsValid(InstigatorActor))
		{
			return ECalSupportEnemyKind::Other;
		}
		if (InstigatorActor->IsA<ACalyxTrainingDummy>())
		{
			return ECalSupportEnemyKind::TrainingDummy;
		}
		if (InstigatorActor->IsA<ABellowBull>())
		{
			return ECalSupportEnemyKind::BellowBull;
		}
		if (const AReachMachine* Machine = Cast<AReachMachine>(InstigatorActor))
		{
			return Machine->Kind() == ECalMachine::Fanear
				? ECalSupportEnemyKind::Fanear
				: ECalSupportEnemyKind::Sower;
		}
		if (InstigatorActor->IsA<AScrapHound>())
		{
			return ECalSupportEnemyKind::Hound;
		}
		return ECalSupportEnemyKind::Other;
	}

	uint8 BumpNonZeroSerial(uint8 Current)
	{
		const uint8 Next = static_cast<uint8>(Current + 1u);
		return Next == 0u ? 1u : Next;
	}
}

// ---------------------------------------------------------------- Pure CalyxSupportRules

namespace CalyxSupportRules
{
	float SanitizeHealingScale(float Scale)
	{
		return (FMath::IsFinite(Scale) && Scale > 0.0f)
			? FMath::Clamp(Scale, 0.25f, 3.0f)
			: 1.0f;
	}

	ECalSupportAilment ClassifyIncomingAilment(ECalSupportEnemyKind EnemyKind, int32 AttackIndex)
	{
		switch (EnemyKind)
		{
		case ECalSupportEnemyKind::BellowBull:
			if (AttackIndex == 1) // AttackIdxSweep (Vapor Sweep)
			{
				return ECalSupportAilment::Burn;
			}
			if (AttackIndex == 4) // AttackIdxPressure (Pressure Collapse)
			{
				return ECalSupportAilment::Corrupt;
			}
			return ECalSupportAilment::None;

		case ECalSupportEnemyKind::Fanear:
			if (AttackIndex == 1) // Focused Pulse
			{
				return ECalSupportAilment::Shock;
			}
			return ECalSupportAilment::None;

		case ECalSupportEnemyKind::TrainingDummy:
		case ECalSupportEnemyKind::Hound:
		case ECalSupportEnemyKind::Sower:
		case ECalSupportEnemyKind::Other:
		default:
			return ECalSupportAilment::None;
		}
	}

	float DefaultAilmentDuration(ECalSupportAilment Ailment)
	{
		switch (Ailment)
		{
		case ECalSupportAilment::Burn:    return BurnDurationSec;
		case ECalSupportAilment::Shock:   return ShockDurationSec;
		case ECalSupportAilment::Corrupt: return CorruptDurationSec;
		default:                          return 0.0f;
		}
	}

	bool IsBurning(const FCalSupportStatusRep& Status, double Now)
	{
		return Now + TimeEpsilon < Status.BurnEndTime;
	}

	bool IsShocked(const FCalSupportStatusRep& Status, double Now)
	{
		return Now + TimeEpsilon < Status.ShockEndTime;
	}

	bool IsCorrupted(const FCalSupportStatusRep& Status, double Now)
	{
		return Now + TimeEpsilon < Status.CorruptEndTime;
	}

	bool HasAnyAilment(const FCalSupportStatusRep& Status, double Now)
	{
		return IsBurning(Status, Now) || IsShocked(Status, Now) || IsCorrupted(Status, Now);
	}

	float AilmentRemaining(double EndTime, double Now)
	{
		if (Now + TimeEpsilon >= EndTime)
		{
			return 0.0f;
		}
		return static_cast<float>(FMath::Max(0.0, EndTime - Now));
	}

	float HealingReceivedMultiplier(const FCalSupportStatusRep& Status, double Now)
	{
		return IsCorrupted(Status, Now) ? CorruptHealReceivedMultiplier : 1.0f;
	}

	float ShieldGainMultiplier(const FCalSupportStatusRep& Status, double Now)
	{
		return IsShocked(Status, Now) ? ShockShieldGainMultiplier : 1.0f;
	}

	float StaminaRegenMultiplier(const FCalSupportStatusRep& Status, double Now)
	{
		return IsShocked(Status, Now) ? ShockStaminaRegenMultiplier : 1.0f;
	}

	int32 ActiveShield(const FCalSupportStatusRep& Status, double Now)
	{
		if (Status.ShieldAmount == 0 || Now + TimeEpsilon >= Status.ShieldEndTime)
		{
			return 0;
		}
		return static_cast<int32>(Status.ShieldAmount);
	}

	int32 ActiveShieldMax(const FCalSupportStatusRep& Status, double Now)
	{
		if (ActiveShield(Status, Now) <= 0)
		{
			return 0;
		}
		return FMath::Max(static_cast<int32>(Status.ShieldAmount), static_cast<int32>(Status.ShieldMaxAmount));
	}

	float ShieldRemaining(const FCalSupportStatusRep& Status, double Now)
	{
		if (ActiveShield(Status, Now) <= 0)
		{
			return 0.0f;
		}
		return static_cast<float>(FMath::Max(0.0, Status.ShieldEndTime - Now));
	}

	float BeaconRemaining(const FCalSupportStatusRep& Status, double Now)
	{
		if (Now + TimeEpsilon >= Status.BeaconEndTime)
		{
			return 0.0f;
		}
		return static_cast<float>(FMath::Max(0.0, Status.BeaconEndTime - Now));
	}

	float RescueDuration(float NormalSeconds, const FCalSupportStatusRep& Status, double Now)
	{
		if (!FMath::IsFinite(NormalSeconds) || NormalSeconds <= 0.0f)
		{
			return 0.0f;
		}
		if (BeaconRemaining(Status, Now) <= 0.0f)
		{
			return NormalSeconds;
		}
		const float MinSec = FMath::Min(NormalSeconds, BeaconMinRescueDurationSec);
		const float Speed = FMath::Max(1.f, CalyxWeapons::Mender().Beacon.ReviveSpeedMultiplier);
		return FMath::Clamp(NormalSeconds / Speed, MinSec, NormalSeconds);
	}

	int32 RevivedHp(int32 MaxHp, bool bBeaconActive)
	{
		if (MaxHp <= 0) return 0;
		const int32 Base = CalyxRescue::ComputeRevivedHp(MaxHp);
		const int32 Bonus = bBeaconActive ? CalyxWeapons::Mender().Beacon.ReviveHealBonus : 0;
		return Base + FMath::Clamp(Bonus, 0, MaxHp - Base);
	}

	int32 ComputeHealAmount(int32 BaseHeal, float CasterHealingScale, float TargetHealReceivedMult)
	{
		if (BaseHeal <= 0)
		{
			return 0;
		}
		const float SafeCaster = SanitizeHealingScale(CasterHealingScale);
		const float SafeRecv = (FMath::IsFinite(TargetHealReceivedMult) && TargetHealReceivedMult > 0.0f)
			? FMath::Clamp(TargetHealReceivedMult, 0.25f, 2.0f)
			: 1.0f;
		const float Total = static_cast<float>(BaseHeal) * SafeCaster * SafeRecv;
		return FMath::Max(1, FMath::RoundToInt(Total));
	}

	int32 ComputeEffectiveRestore(int32 CurrentHp, int32 MaxHp, int32 RequestedHeal)
	{
		// Strictly refuse dead/downed players (Hp <= 0) and full-HP overheals.
		if (CurrentHp <= 0 || MaxHp <= 0 || RequestedHeal <= 0 || CurrentHp >= MaxHp)
		{
			return 0;
		}
		return FMath::Min(RequestedHeal, MaxHp - CurrentHp);
	}

	bool ShouldRecordHealingThreat(int32 Restored, bool bIsSelf)
	{
		return Restored > 0 && !bIsSelf;
	}

	int32 ComputeShieldAmount(int32 BaseShield, float CasterHealingScale, float TargetShieldGainMult)
	{
		if (BaseShield <= 0)
		{
			return 0;
		}
		const float SafeCaster = SanitizeHealingScale(CasterHealingScale);
		const float SafeGain = (FMath::IsFinite(TargetShieldGainMult) && TargetShieldGainMult > 0.0f)
			? FMath::Clamp(TargetShieldGainMult, 0.5f, 1.5f)
			: 1.0f;
		const int32 Raw = FMath::RoundToInt(static_cast<float>(BaseShield) * SafeCaster * SafeGain);
		return FMath::Clamp(Raw, BeaconMinShield, BeaconMaxShield);
	}

	bool ApplyAilment(
		FCalSupportStatusRep& Status,
		FCalyxSupportAilmentTickTimers& Timers,
		ECalSupportAilment Ailment,
		double Now,
		float DurationOverrideSec)
	{
		if (Ailment == ECalSupportAilment::None)
		{
			return false;
		}
		const float Duration = (DurationOverrideSec > 0.0f && FMath::IsFinite(DurationOverrideSec))
			? FMath::Clamp(DurationOverrideSec, 0.5f, 15.0f)
			: DefaultAilmentDuration(Ailment);
		if (Duration <= 0.0f)
		{
			return false;
		}

		const double NewEnd = Now + static_cast<double>(Duration);
		switch (Ailment)
		{
		case ECalSupportAilment::Burn:
		{
			const bool bWasActive = IsBurning(Status, Now);
			Status.BurnEndTime = FMath::Max(Status.BurnEndTime, NewEnd);
			if (!bWasActive || Timers.NextBurnTickAt <= InactiveTime + 1.0)
			{
				Timers.NextBurnTickAt = Now + static_cast<double>(BurnTickIntervalSec);
			}
			return true;
		}
		case ECalSupportAilment::Shock:
		{
			const bool bWasActive = IsShocked(Status, Now);
			Status.ShockEndTime = FMath::Max(Status.ShockEndTime, NewEnd);
			if (!bWasActive || Timers.NextShockTickAt <= InactiveTime + 1.0)
			{
				Timers.NextShockTickAt = Now + static_cast<double>(ShockTickIntervalSec);
			}
			return true;
		}
		case ECalSupportAilment::Corrupt:
		{
			const bool bWasActive = IsCorrupted(Status, Now);
			Status.CorruptEndTime = FMath::Max(Status.CorruptEndTime, NewEnd);
			if (!bWasActive || Timers.NextCorruptTickAt <= InactiveTime + 1.0)
			{
				Timers.NextCorruptTickAt = Now + static_cast<double>(CorruptTickIntervalSec);
			}
			return true;
		}
		default:
			return false;
		}
	}

	uint8 CleanseAllAilments(
		FCalSupportStatusRep& Status,
		FCalyxSupportAilmentTickTimers& Timers,
		double Now)
	{
		uint8 Cleansed = 0u;
		if (IsBurning(Status, Now))
		{
			Cleansed |= AilmentBitBurn;
		}
		if (IsShocked(Status, Now))
		{
			Cleansed |= AilmentBitShock;
		}
		if (IsCorrupted(Status, Now))
		{
			Cleansed |= AilmentBitCorrupt;
		}

		Status.BurnEndTime = InactiveTime;
		Status.ShockEndTime = InactiveTime;
		Status.CorruptEndTime = InactiveTime;
		Timers.Reset();

		if (Cleansed != 0u)
		{
			Status.CleanseSerial = BumpNonZeroSerial(Status.CleanseSerial);
			Status.LastCleanseTime = Now;
		}
		return Cleansed;
	}

	bool ApplyShield(FCalSupportStatusRep& Status, int32 NewShieldAmount, float DurationSec, double Now)
	{
		if (NewShieldAmount <= 0 || !FMath::IsFinite(DurationSec) || DurationSec <= 0.0f)
		{
			return false;
		}
		const int32 Clamped = FMath::Clamp(NewShieldAmount, 1, BeaconMaxShield);
		const int32 Existing = ActiveShield(Status, Now);
		const int32 FinalAmount = FMath::Clamp(FMath::Max(Existing, Clamped), 1, BeaconMaxShield);
		const int32 FinalMax = FMath::Max(FinalAmount, Existing > 0 ? static_cast<int32>(Status.ShieldMaxAmount) : FinalAmount);
		const double NewEnd = Now + static_cast<double>(DurationSec);

		Status.ShieldAmount = static_cast<uint8>(FinalAmount);
		Status.ShieldMaxAmount = static_cast<uint8>(FMath::Clamp(FinalMax, 1, BeaconMaxShield));
		Status.ShieldEndTime = Existing > 0 ? FMath::Max(Status.ShieldEndTime, NewEnd) : NewEnd;
		return true;
	}

	bool ApplyBeacon(FCalSupportStatusRep& Status, float DurationSec, double Now)
	{
		if (!FMath::IsFinite(DurationSec) || DurationSec <= 0.0f)
		{
			return false;
		}
		const double NewEnd = Now + static_cast<double>(DurationSec);
		Status.BeaconEndTime = FMath::Max(Status.BeaconEndTime, NewEnd);
		return true;
	}

	int32 AbsorbDamage(FCalSupportStatusRep& Status, int32 IncomingDamage, double Now, int32& OutAbsorbed)
	{
		OutAbsorbed = 0;
		if (IncomingDamage <= 0)
		{
			return 0;
		}
		const int32 Current = ActiveShield(Status, Now);
		if (Current <= 0)
		{
			if (Status.ShieldAmount != 0)
			{
				Status.ShieldAmount = 0;
				Status.ShieldMaxAmount = 0;
				Status.ShieldEndTime = InactiveTime;
			}
			return IncomingDamage;
		}

		OutAbsorbed = FMath::Min(IncomingDamage, Current);
		const int32 RemainingShield = Current - OutAbsorbed;
		if (RemainingShield <= 0)
		{
			Status.ShieldAmount = 0;
			Status.ShieldMaxAmount = 0;
			Status.ShieldEndTime = InactiveTime;
		}
		else
		{
			Status.ShieldAmount = static_cast<uint8>(RemainingShield);
		}
		Status.ShieldAbsorbSerial = BumpNonZeroSerial(Status.ShieldAbsorbSerial);
		Status.LastShieldAbsorbTime = Now;
		return IncomingDamage - OutAbsorbed;
	}

	int32 StepAilmentTicks(
		FCalSupportStatusRep& Status,
		FCalyxSupportAilmentTickTimers& Timers,
		double Now,
		bool bProtectedOrSafe,
		int32 CurrentHp,
		int32& OutShieldAbsorbed)
	{
		OutShieldAbsorbed = 0;
		int32 PendingDamage = 0;

		auto ProcessOne = [&](double& EndTime, double& NextTickAt, float IntervalSec, int32 TickDamage)
		{
			if (EndTime <= InactiveTime + 1.0 || (NextTickAt <= InactiveTime + 1.0 && Now + TimeEpsilon >= EndTime))
			{
				NextTickAt = InactiveTime;
				return;
			}
			if (NextTickAt <= InactiveTime + 1.0)
			{
				NextTickAt = Now + static_cast<double>(IntervalSec);
			}
			int32 Guard = 0;
			while (Guard < 4 && NextTickAt <= Now + TimeEpsilon && NextTickAt <= EndTime + TimeEpsilon)
			{
				++Guard;
				if (!bProtectedOrSafe && CurrentHp > AilmentMinRemainingHp)
				{
					PendingDamage += TickDamage;
				}
				NextTickAt += static_cast<double>(IntervalSec);
			}
			if (Now + TimeEpsilon >= EndTime)
			{
				// Leave EndTime intact so clients expire passively on synced clock with zero net update.
				NextTickAt = InactiveTime;
			}
		};

		ProcessOne(Status.BurnEndTime, Timers.NextBurnTickAt, BurnTickIntervalSec, BurnTickDamage);
		ProcessOne(Status.ShockEndTime, Timers.NextShockTickAt, ShockTickIntervalSec, ShockTickDamage);
		ProcessOne(Status.CorruptEndTime, Timers.NextCorruptTickAt, CorruptTickIntervalSec, CorruptTickDamage);

		if (PendingDamage <= 0 || bProtectedOrSafe || CurrentHp <= AilmentMinRemainingHp)
		{
			return 0;
		}

		// Timed shield absorbs ailment tick damage cleanly before HP is touched.
		const int32 AfterShield = AbsorbDamage(Status, PendingDamage, Now, OutShieldAbsorbed);
		if (AfterShield <= 0)
		{
			return 0;
		}
		const int32 MaxAllowedLoss = FMath::Max(0, CurrentHp - AilmentMinRemainingHp);
		return FMath::Min(AfterShield, MaxAllowedLoss);
	}

	bool CanReceiveStandingAid(const FCalyxSupportTargetCheck& Check, bool bAllowSelf)
	{
		if (!Check.bCasterCanAct)
		{
			return false;
		}
		if (Check.bSameActor)
		{
			return bAllowSelf
				&& Check.bTargetEnteredWorld
				&& Check.bTargetConnected
				&& !Check.bTargetAway
				&& Check.bTargetAlive
				&& !Check.bTargetDowned
				&& Check.bInRange
				&& Check.bHasLineOfSight;
		}
		return Check.bAllied
			&& Check.bTargetEnteredWorld
			&& Check.bTargetConnected
			&& !Check.bTargetAway
			&& Check.bSameFoundrySide
			&& Check.bTargetAlive
			&& !Check.bTargetDowned
			&& Check.bInRange
			&& Check.bHasLineOfSight;
	}

	bool CanReceiveBeacon(const FCalyxSupportTargetCheck& Check)
	{
		// Beacon never targets self as an allied target (standing self-shield fallback is separate and never revives).
		if (!Check.bCasterCanAct || Check.bSameActor || !Check.bAllied)
		{
			return false;
		}
		if (!Check.bTargetEnteredWorld || !Check.bTargetConnected || Check.bTargetAway || !Check.bSameFoundrySide)
		{
			return false;
		}
		if (!Check.bInRange || !Check.bHasLineOfSight)
		{
			return false;
		}
		// Eligible if either downed (in Foundry) or alive/standing (never non-Foundry dead).
		return Check.bTargetDowned || Check.bTargetAlive;
	}

	float ScoreHealBeamCandidate(bool bInjured, float HpRatio, float AngleCos, float DistCm)
	{
		const float SafeRatio = FMath::Clamp(HpRatio, 0.0f, 1.0f);
		const float InjuredBias = bInjured ? 100.0f : 0.0f;
		const float MissingHpScore = (1.0f - SafeRatio) * 18.0f;
		const float AimScore = FMath::Clamp(AngleCos, -1.0f, 1.0f) * 35.0f;
		const float DistPenalty = FMath::Clamp(DistCm / FMath::Max(1.0f, CalyxWeapons::Mender().HealBeam.RangeCm), 0.0f, 2.0f) * 6.0f;
		return InjuredBias + MissingHpScore + AimScore - DistPenalty;
	}

	float ScoreBeaconCandidate(bool bDowned, bool bRescuing, float HpRatio, float AngleCos, float DistCm)
	{
		const float SafeRatio = FMath::Clamp(HpRatio, 0.0f, 1.0f);
		const float PriorityBias = bDowned ? 200.0f : (bRescuing ? 120.0f : 0.0f);
		const float MissingHpScore = (1.0f - SafeRatio) * 16.0f;
		const float AimScore = FMath::Clamp(AngleCos, -1.0f, 1.0f) * 30.0f;
		const float DistPenalty = FMath::Clamp(DistCm / FMath::Max(1.0f, CalyxWeapons::Mender().Beacon.RangeCm), 0.0f, 2.0f) * 5.0f;
		return PriorityBias + MissingHpScore + AimScore - DistPenalty;
	}

	bool IsCueFresh(double CueTime, double Now)
	{
		if (CueTime <= InactiveTime + 1.0)
		{
			return false;
		}
		const double Age = Now - CueTime;
		return Age >= -0.15 && Age <= static_cast<double>(CosmeticCueFreshnessSec);
	}

	bool ResetStatusAndTimers(FCalSupportStatusRep& Status, FCalyxSupportAilmentTickTimers& Timers)
	{
		const FCalSupportStatusRep Prev = Status;
		Status.BurnEndTime = InactiveTime;
		Status.ShockEndTime = InactiveTime;
		Status.CorruptEndTime = InactiveTime;
		Status.ShieldAmount = 0;
		Status.ShieldMaxAmount = 0;
		Status.ShieldEndTime = InactiveTime;
		Status.BeaconEndTime = InactiveTime;
		Timers.Reset();
		return Status != Prev;
	}

	bool ResetCircle(FCalSupportCircleRep& Circle)
	{
		const FCalSupportCircleRep Prev = Circle;
		Circle.Center = FVector::ZeroVector;
		Circle.RadiusCm = 0.0f;
		Circle.StartTime = InactiveTime;
		Circle.EndTime = InactiveTime;
		return Circle != Prev;
	}

	bool ResetBeam(FCalSupportBeamRep& Beam)
	{
		const FCalSupportBeamRep Prev = Beam;
		Beam.TargetPoint = FVector::ZeroVector;
		Beam.EndTime = InactiveTime;
		Beam.bConnected = false;
		return Beam != Prev;
	}
}

// ---------------------------------------------------------------- UCalyxSupportComponent

UCalyxSupportComponent::UCalyxSupportComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCalyxSupportComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCalyxSupportComponent, Status);
	DOREPLIFETIME(UCalyxSupportComponent, Circle);
	DOREPLIFETIME(UCalyxSupportComponent, Beam);
	DOREPLIFETIME(UCalyxSupportComponent, CastCue);
}

void UCalyxSupportComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopAilmentTimer();
	StopCircleTimer();
	Super::EndPlay(EndPlayReason);
}

bool UCalyxSupportComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner != nullptr && Owner->HasAuthority();
}

void UCalyxSupportComponent::NotifyOwnerNetUpdate() const
{
	if (AActor* Owner = GetOwner())
	{
		Owner->ForceNetUpdate();
	}
}

double UCalyxSupportComponent::GetClockTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	if (const AGameStateBase* GS = World->GetGameState())
	{
		return GS->GetServerWorldTimeSeconds();
	}
	return World->GetTimeSeconds();
}

FString UCalyxSupportComponent::PlayerTag(const ACalyxCharacter* Player)
{
	if (!Player)
	{
		return TEXT("unknown");
	}
	return Player->Seat <= 1 ? Player->SeatName() : FString::Printf(TEXT("P%d"), Player->Seat + 1);
}

// ---------------------------------------------------------------- Read-only HUD & presentation queries

bool UCalyxSupportComponent::Burning() const
{
	return CalyxSupportRules::IsBurning(Status, GetClockTime());
}

bool UCalyxSupportComponent::Shocked() const
{
	return CalyxSupportRules::IsShocked(Status, GetClockTime());
}

bool UCalyxSupportComponent::Corrupted() const
{
	return CalyxSupportRules::IsCorrupted(Status, GetClockTime());
}

int32 UCalyxSupportComponent::Shield() const
{
	return CalyxSupportRules::ActiveShield(Status, GetClockTime());
}

float UCalyxSupportComponent::BeaconRemaining() const
{
	return CalyxSupportRules::BeaconRemaining(Status, GetClockTime());
}

bool UCalyxSupportComponent::HasAnyAilment() const
{
	return CalyxSupportRules::HasAnyAilment(Status, GetClockTime());
}

float UCalyxSupportComponent::BurnRemaining() const
{
	return CalyxSupportRules::AilmentRemaining(Status.BurnEndTime, GetClockTime());
}

float UCalyxSupportComponent::ShockRemaining() const
{
	return CalyxSupportRules::AilmentRemaining(Status.ShockEndTime, GetClockTime());
}

float UCalyxSupportComponent::CorruptRemaining() const
{
	return CalyxSupportRules::AilmentRemaining(Status.CorruptEndTime, GetClockTime());
}

float UCalyxSupportComponent::HealingReceivedMultiplier() const
{
	return CalyxSupportRules::HealingReceivedMultiplier(Status, GetClockTime());
}

float UCalyxSupportComponent::ShieldGainMultiplier() const
{
	return CalyxSupportRules::ShieldGainMultiplier(Status, GetClockTime());
}

float UCalyxSupportComponent::StaminaRegenMultiplier() const
{
	return CalyxSupportRules::StaminaRegenMultiplier(Status, GetClockTime());
}

int32 UCalyxSupportComponent::ShieldMax() const
{
	return CalyxSupportRules::ActiveShieldMax(Status, GetClockTime());
}

float UCalyxSupportComponent::Shield01() const
{
	const int32 MaxVal = ShieldMax();
	return MaxVal > 0 ? FMath::Clamp(static_cast<float>(Shield()) / static_cast<float>(MaxVal), 0.0f, 1.0f) : 0.0f;
}

float UCalyxSupportComponent::ShieldRemaining() const
{
	return CalyxSupportRules::ShieldRemaining(Status, GetClockTime());
}

bool UCalyxSupportComponent::HasBeacon() const
{
	return BeaconRemaining() > 0.0f;
}

float UCalyxSupportComponent::Beacon01() const
{
	return FMath::Clamp(BeaconRemaining() / CalyxWeapons::Mender().Beacon.DurationSec, 0.0f, 1.0f);
}

bool UCalyxSupportComponent::HasActiveCircle() const
{
	return Circle.RadiusCm > 0.0f && GetClockTime() + CalyxSupportRules::TimeEpsilon < Circle.EndTime;
}

float UCalyxSupportComponent::CircleRemaining() const
{
	if (!HasActiveCircle())
	{
		return 0.0f;
	}
	return static_cast<float>(FMath::Max(0.0, Circle.EndTime - GetClockTime()));
}

float UCalyxSupportComponent::CircleProgress01() const
{
	if (!HasActiveCircle())
	{
		return 0.0f;
	}
	const double Duration = Circle.EndTime - Circle.StartTime;
	if (Duration <= CalyxSupportRules::TimeEpsilon)
	{
		return 0.0f;
	}
	return FMath::Clamp(static_cast<float>((GetClockTime() - Circle.StartTime) / Duration), 0.0f, 1.0f);
}

bool UCalyxSupportComponent::HasActiveBeam() const
{
	return GetClockTime() + CalyxSupportRules::TimeEpsilon < Beam.EndTime;
}

FVector UCalyxSupportComponent::BeamStart() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() + FVector(0.0, 0.0, 44.0) : FVector::ZeroVector;
}

float UCalyxSupportComponent::BeamRemaining() const
{
	if (!HasActiveBeam())
	{
		return 0.0f;
	}
	return static_cast<float>(FMath::Max(0.0, Beam.EndTime - GetClockTime()));
}

float UCalyxSupportComponent::PurgeCueAge() const
{
	if (CastCue.PurgeSerial == 0)
	{
		return -1.0f;
	}
	return static_cast<float>(FMath::Max(0.0, GetClockTime() - CastCue.PurgeTime));
}

float UCalyxSupportComponent::BeaconCueAge() const
{
	if (CastCue.BeaconSerial == 0)
	{
		return -1.0f;
	}
	return static_cast<float>(FMath::Max(0.0, GetClockTime() - CastCue.BeaconTime));
}

float UCalyxSupportComponent::CleanseCueAge() const
{
	if (Status.CleanseSerial == 0)
	{
		return -1.0f;
	}
	return static_cast<float>(FMath::Max(0.0, GetClockTime() - Status.LastCleanseTime));
}

float UCalyxSupportComponent::ShieldAbsorbCueAge() const
{
	if (Status.ShieldAbsorbSerial == 0)
	{
		return -1.0f;
	}
	return static_cast<float>(FMath::Max(0.0, GetClockTime() - Status.LastShieldAbsorbTime));
}

// ---------------------------------------------------------------- Authority hooks

void UCalyxSupportComponent::Resolve(ECalAction Action, float /*DrawAlpha*/)
{
	ACalyxCharacter* Caster = Cast<ACalyxCharacter>(GetOwner());
	if (!HasOwnerAuthority() || !IsValid(Caster) || !Caster->CanAct() || !Caster->GetController() || !GetWorld())
	{
		return;
	}
	if (const ACalyxPlayerState* CasterPS = Caster->GetPlayerState<ACalyxPlayerState>())
	{
		if (CasterPS->IsAway() || CasterPS->IsInactive())
		{
			return;
		}
	}

	const FCalGearStats GearStats = CalyxCombatStats::StatsFor(Caster, ECalyxWeapon::Mender);
	const float HealingScale = CalyxSupportRules::SanitizeHealingScale(GearStats.HealingScale);
	const double Now = GetClockTime();

	switch (Action)
	{
	case ECalAction::HealBeam:
		ResolveHealBeam(*Caster, HealingScale, Now);
		break;
	case ECalAction::Circle:
		ResolveCircle(*Caster, HealingScale, Now);
		break;
	case ECalAction::Purge:
		ResolvePurge(*Caster, HealingScale, Now);
		break;
	case ECalAction::Beacon:
		ResolveBeacon(*Caster, HealingScale, Now);
		break;
	default:
		break;
	}
}

int32 UCalyxSupportComponent::Absorb(int32 Damage)
{
	if (Damage <= 0 || !HasOwnerAuthority())
	{
		return FMath::Max(0, Damage);
	}
	const double Now = GetClockTime();
	int32 Absorbed = 0;
	const int32 Remaining = CalyxSupportRules::AbsorbDamage(Status, Damage, Now, Absorbed);
	if (Absorbed > 0)
	{
		if (const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner()))
		{
			ClientSupportFeedback(
				ECalAction::Beacon,
				OwnerChar->GetActorLocation() + FVector(0.0, 0.0, 48.0),
				Absorbed,
				FCalyxSupportReceipt::FlagIncoming | FCalyxSupportReceipt::FlagAbsorbed);
			FCalyxTelemetry::Event(GetWorld(), TEXT("support_absorb"), FString::Printf(
				TEXT("\"who\":\"%s\",\"absorbed\":%d,\"left\":%d,\"shield\":%d"),
				*PlayerTag(OwnerChar), Absorbed, Remaining, static_cast<int32>(Status.ShieldAmount)));
		}
		NotifyOwnerNetUpdate();
	}
	return Remaining;
}

void UCalyxSupportComponent::Damaged(AActor* InstigatorActor, int32 AttackIndex, int32 AppliedDamage)
{
	if (!HasOwnerAuthority() || AppliedDamage <= 0 || !IsValid(InstigatorActor))
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (!IsValid(OwnerChar) || !OwnerChar->Hunt || OwnerChar->Hunt->IsDefeated() || !OwnerChar->CanAct())
	{
		return;
	}

	const ECalSupportEnemyKind EnemyKind = IdentifyEnemyKind(InstigatorActor);
	const ECalSupportAilment Ailment = CalyxSupportRules::ClassifyIncomingAilment(EnemyKind, AttackIndex);
	if (Ailment != ECalSupportAilment::None)
	{
		ServerApplyAilment(Ailment);
	}
}

void UCalyxSupportComponent::ServerApplyAilment(ECalSupportAilment Ailment, float DurationOverrideSec)
{
	if (!HasOwnerAuthority() || Ailment == ECalSupportAilment::None)
	{
		return;
	}
	const ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (!IsValid(OwnerChar) || !OwnerChar->Hunt || OwnerChar->Hunt->IsDefeated() || !OwnerChar->CanAct())
	{
		return;
	}

	const double Now = GetClockTime();
	if (CalyxSupportRules::ApplyAilment(Status, AilmentTimers, Ailment, Now, DurationOverrideSec))
	{
		EnsureAilmentTimerRunning();
		FCalyxTelemetry::Event(GetWorld(), TEXT("support_ailment"), FString::Printf(
			TEXT("\"who\":\"%s\",\"ailment\":%u,\"dur\":%.2f"),
			*PlayerTag(OwnerChar),
			static_cast<uint32>(Ailment),
			DurationOverrideSec > 0.0f ? DurationOverrideSec : CalyxSupportRules::DefaultAilmentDuration(Ailment)));
		NotifyOwnerNetUpdate();
	}
}

float UCalyxSupportComponent::RescueDuration(float NormalSeconds) const
{
	return CalyxSupportRules::RescueDuration(NormalSeconds, Status, GetClockTime());
}

void UCalyxSupportComponent::ResetState()
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	StopAilmentTimer();
	StopCircleTimer();

	const bool bChangedStatus = CalyxSupportRules::ResetStatusAndTimers(Status, AilmentTimers);
	const bool bChangedCircle = CalyxSupportRules::ResetCircle(Circle);
	const bool bChangedBeam = CalyxSupportRules::ResetBeam(Beam);
	CircleTickHealingScale = 1.0f;
	CircleTicksRemaining = 0;
	bCircleInFoundry = false;

	if (bChangedStatus || bChangedCircle || bChangedBeam)
	{
		NotifyOwnerNetUpdate();
	}
}

// ---------------------------------------------------------------- Authority support action resolvers

void UCalyxSupportComponent::ResolveHealBeam(ACalyxCharacter& Caster, float HealingScale, double Now)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const auto& BeamRules = CalyxWeapons::Mender().HealBeam;
	const int32 BaseHeal = BeamRules.HealPerTick;
	const float RangeCm = BeamRules.RangeCm;
	const float HalfAngleDeg = BeamRules.HalfAngleDeg;
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(HalfAngleDeg));

	const FVector AimOrigin = Caster.GetActorLocation() + FVector(0.0, 0.0, 48.0);
	FVector AimDir = Caster.GetControlRotation().Vector().GetSafeNormal();
	if (AimDir.IsNearlyZero())
	{
		AimDir = Caster.GetActorForwardVector().GetSafeNormal();
	}

	ACalyxCharacter* BestAlly = nullptr;
	float BestScore = -FLT_MAX;

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == &Caster)
		{
			continue;
		}
		const FVector CandChest = Candidate->GetActorLocation() + FVector(0.0, 0.0, 42.0);
		const FVector Delta = CandChest - AimOrigin;
		const float DistCm = static_cast<float>(Delta.Size());
		if (DistCm <= KINDA_SMALL_NUMBER || DistCm > RangeCm)
		{
			continue;
		}
		const float CosAngle = static_cast<float>(FVector::DotProduct(Delta / DistCm, AimDir));
		if (CosAngle < MinCos)
		{
			continue;
		}
		const FCalyxSupportTargetCheck Check = BuildTargetCheck(
			Caster, *Candidate, AimOrigin, RangeCm, CalyxSupportRules::HealBeamMaxVerticalDeltaCm, true);
		if (!CalyxSupportRules::CanReceiveStandingAid(Check, false))
		{
			continue;
		}

		const int32 CurHp = Candidate->Hunt ? Candidate->Hunt->Hp : UHuntPlayerComponent::MaxHp;
		const bool bInjured = CurHp > 0 && CurHp < UHuntPlayerComponent::MaxHp;
		const float HpRatio = static_cast<float>(CurHp) / static_cast<float>(UHuntPlayerComponent::MaxHp);
		const float Score = CalyxSupportRules::ScoreHealBeamCandidate(bInjured, HpRatio, CosAngle, DistCm);
		if (Score > BestScore)
		{
			BestScore = Score;
			BestAlly = Candidate;
		}
	}

	if (BestAlly)
	{
		ApplyHeal(Caster, *BestAlly, BaseHeal, HealingScale, ECalAction::HealBeam, false, Now);
		Beam.TargetPoint = BestAlly->GetActorLocation() + FVector(0.0, 0.0, 42.0);
		Beam.bConnected = true;
	}
	else
	{
		// No ally locked: project beam visually along aim line to first solid wall or max range.
		FVector EndPt = AimOrigin + AimDir * RangeCm;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxHealBeamAim), false, &Caster);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, AimOrigin, EndPt, ECC_Visibility, Params))
		{
			EndPt = Hit.ImpactPoint;
		}
		Beam.TargetPoint = EndPt;
		Beam.bConnected = false;
	}

	Beam.Serial = BumpNonZeroSerial(Beam.Serial);
	Beam.EndTime = Now + static_cast<double>(CalyxSupportRules::HealBeamDisplayDurationSec);
	NotifyOwnerNetUpdate();
}

void UCalyxSupportComponent::ResolveCircle(ACalyxCharacter& Caster, float HealingScale, double Now)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const auto& Zone = CalyxWeapons::Mender().Circle;
	const float RadiusCm = Zone.RadiusCm;
	const float DurationSec = Zone.DurationSec;
	const float CastRangeCm = Zone.RangeCm;

	StopCircleTimer();

	const FVector GroundCenter = ResolveCirclePlacement(Caster, CastRangeCm);
	bCircleInFoundry = CalyxRescue::IsInFoundry(GroundCenter);
	CircleTickHealingScale = HealingScale;
	CircleTicksRemaining = Zone.TickCount;

	Circle.Serial = BumpNonZeroSerial(Circle.Serial);
	Circle.Center = GroundCenter;
	Circle.RadiusCm = RadiusCm;
	Circle.StartTime = Now;
	Circle.EndTime = Now + static_cast<double>(DurationSec);

	FCalyxTelemetry::Event(World, TEXT("support_circle"), FString::Printf(
		TEXT("\"who\":\"%s\",\"p\":[%.1f,%.1f,%.1f],\"r\":%.0f,\"dur\":%.2f"),
		*PlayerTag(&Caster), GroundCenter.X, GroundCenter.Y, GroundCenter.Z, RadiusCm, DurationSec));

	// Deliver immediate initial healing pulse, then tick at 1.0s intervals for remaining pulses.
	ServerTickCircle();

	if (CircleTicksRemaining > 0 && Now + CalyxSupportRules::TimeEpsilon < Circle.EndTime)
	{
		World->GetTimerManager().SetTimer(
			CircleTimer,
			this,
			&UCalyxSupportComponent::ServerTickCircle,
			Zone.TickIntervalSec,
			true);
	}
	NotifyOwnerNetUpdate();
}

void UCalyxSupportComponent::ResolvePurge(ACalyxCharacter& Caster, float HealingScale, double Now)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const auto& Purge = CalyxWeapons::Mender().Purge;
	const float RadiusCm = Purge.RadiusCm;
	const FVector Origin = Caster.GetActorLocation();

	int32 AffectedCount = 0;
	int32 CleansedCount = 0;

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate))
		{
			continue;
		}
		const FCalyxSupportTargetCheck Check = BuildTargetCheck(
			Caster, *Candidate, Origin, RadiusCm, CalyxSupportRules::PurgeMaxVerticalDeltaCm, Candidate != &Caster);
		if (!CalyxSupportRules::CanReceiveStandingAid(Check, true))
		{
			continue;
		}

		// Cleanse BEFORE healing so Corrupt's healing reduction is stripped prior to the burst heal.
		uint8 CleansedMask = 0u;
		if (Candidate->Support)
		{
			CleansedMask = CalyxSupportRules::CleanseAllAilments(Candidate->Support->Status, Candidate->Support->AilmentTimers, Now);
			if (CleansedMask != 0u)
			{
				Candidate->Support->StopAilmentTimer();
				Candidate->Support->NotifyOwnerNetUpdate();
				++CleansedCount;
			}
		}

		const int32 Restored = ApplyHeal(Caster, *Candidate, Purge.BurstHeal, HealingScale, ECalAction::Purge, CleansedMask != 0u, Now);
		if (CleansedMask != 0u && Restored == 0 && Candidate->Support)
		{
			// Still send a cleanse receipt when the target was at full HP.
			Candidate->Support->ClientSupportFeedback(
				ECalAction::Purge,
				Candidate->GetActorLocation() + FVector(0.0, 0.0, 52.0),
				0,
				FCalyxSupportReceipt::FlagIncoming | FCalyxSupportReceipt::FlagCleansed);
		}
		if (CleansedMask != 0u || Restored > 0)
		{
			++AffectedCount;
		}
	}

	CastCue.PurgeSerial = BumpNonZeroSerial(CastCue.PurgeSerial);
	CastCue.PurgeOrigin = Origin;
	CastCue.PurgeRadiusCm = RadiusCm;
	CastCue.PurgeTime = Now;

	FCalyxTelemetry::Event(World, TEXT("support_purge"), FString::Printf(
		TEXT("\"who\":\"%s\",\"affected\":%d,\"cleansed\":%d,\"r\":%.0f"),
		*PlayerTag(&Caster), AffectedCount, CleansedCount, RadiusCm));

	NotifyOwnerNetUpdate();
}

void UCalyxSupportComponent::ResolveBeacon(ACalyxCharacter& Caster, float HealingScale, double Now)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const auto& Beacon = CalyxWeapons::Mender().Beacon;
	const float RangeCm = Beacon.RangeCm;
	const float BeaconDurSec = Beacon.DurationSec;
	const float ShieldDurSec = Beacon.ShieldSec;
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(CalyxSupportRules::BeaconHalfAngleDeg));

	const FVector AimOrigin = Caster.GetActorLocation() + FVector(0.0, 0.0, 48.0);
	FVector AimDir = Caster.GetControlRotation().Vector().GetSafeNormal();
	if (AimDir.IsNearlyZero())
	{
		AimDir = Caster.GetActorForwardVector().GetSafeNormal();
	}
	const bool bCasterInFoundry = CalyxRescue::IsInFoundry(Caster.GetActorLocation());

	ACalyxCharacter* BestAlly = nullptr;
	float BestScore = -FLT_MAX;

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == &Caster)
		{
			continue;
		}
		const bool bCandDowned = Candidate->Hunt && Candidate->Hunt->IsDowned();
		const FVector CandFocus = Candidate->GetActorLocation() + FVector(0.0, 0.0, bCandDowned ? 18.0 : 42.0);
		const FVector Delta = CandFocus - AimOrigin;
		const float DistCm = static_cast<float>(Delta.Size());
		if (DistCm <= KINDA_SMALL_NUMBER || DistCm > RangeCm)
		{
			continue;
		}
		const float CosAngle = static_cast<float>(FVector::DotProduct(Delta / DistCm, AimDir));
		if (CosAngle < MinCos)
		{
			continue;
		}
		const FCalyxSupportTargetCheck Check = BuildTargetCheck(
			Caster, *Candidate, AimOrigin, RangeCm, CalyxSupportRules::BeaconMaxVerticalDeltaCm, true);
		if (!CalyxSupportRules::CanReceiveBeacon(Check))
		{
			continue;
		}

		const bool bRescuing = Candidate->Hunt && Candidate->Hunt->IsRescuing();
		const int32 CurHp = Candidate->Hunt ? Candidate->Hunt->Hp : UHuntPlayerComponent::MaxHp;
		const float HpRatio = static_cast<float>(FMath::Max(0, CurHp)) / static_cast<float>(UHuntPlayerComponent::MaxHp);
		const float Score = CalyxSupportRules::ScoreBeaconCandidate(bCandDowned, bRescuing, HpRatio, CosAngle, DistCm);
		if (Score > BestScore)
		{
			BestScore = Score;
			BestAlly = Candidate;
		}
	}

	FVector CueTargetPoint = Caster.GetActorLocation();
	bool bAppliedAny = false;

	if (BestAlly && BestAlly->Hunt)
	{
		CueTargetPoint = BestAlly->GetActorLocation();
		if (BestAlly->Hunt->IsDowned())
		{
			// Distant or nearby downed Foundry ally: apply Beacon speedup (never auto-revives).
			bAppliedAny |= GrantBeaconToDowned(Caster, *BestAlly, BeaconDurSec, Now);

			// Also shield the active rescuer or nearest standing ally preparing a proximity rescue.
			ACalyxCharacter* Rescuer = BestAlly->Hunt->GetRescuer();
			if (IsValid(Rescuer) && Rescuer->Hunt && !Rescuer->Hunt->IsDefeated()
				&& (Rescuer == &Caster || CalyxAid::Allied(&Caster, Rescuer))
				&& CalyxRescue::IsInFoundry(Rescuer->GetActorLocation()) == bCasterInFoundry)
			{
				bAppliedAny |= GrantShieldToStanding(Caster, *Rescuer, HealingScale, ShieldDurSec, Now);
			}
			else if (ACalyxCharacter* NearbyHelper = FindNearestStandingAllyNear(
				Caster, BestAlly->GetActorLocation(), Beacon.RadiusCm, bCasterInFoundry))
			{
				bAppliedAny |= GrantShieldToStanding(Caster, *NearbyHelper, HealingScale, ShieldDurSec, Now);
			}
		}
		else if (!BestAlly->Hunt->IsDefeated())
		{
			// Standing ally: grant timed rescue shield, plus beacon any downed ally they are rescuing or standing beside.
			bAppliedAny |= GrantShieldToStanding(Caster, *BestAlly, HealingScale, ShieldDurSec, Now);

			ACalyxCharacter* DownedTarget = BestAlly->Hunt->GetRescueTarget();
			if (!IsValid(DownedTarget) || !DownedTarget->Hunt || !DownedTarget->Hunt->IsDowned())
			{
				DownedTarget = FindNearestDownedAllyNear(
					Caster, BestAlly->GetActorLocation(), Beacon.RadiusCm, bCasterInFoundry);
			}
			if (IsValid(DownedTarget) && DownedTarget != &Caster && CalyxAid::Allied(&Caster, DownedTarget))
			{
				bAppliedAny |= GrantBeaconToDowned(Caster, *DownedTarget, BeaconDurSec, Now);
			}
		}
	}
	else
	{
		// Fallback when no ally is in aim cone: shield self (standing only) and beacon an adjacent downed Foundry ally if present.
		bAppliedAny |= GrantShieldToStanding(Caster, Caster, HealingScale, ShieldDurSec, Now);
		if (ACalyxCharacter* AdjacentDowned = FindNearestDownedAllyNear(
			Caster, Caster.GetActorLocation(), Beacon.RadiusCm, bCasterInFoundry))
		{
			CueTargetPoint = AdjacentDowned->GetActorLocation();
			bAppliedAny |= GrantBeaconToDowned(Caster, *AdjacentDowned, BeaconDurSec, Now);
		}
	}

	if (bAppliedAny)
	{
		CastCue.BeaconSerial = BumpNonZeroSerial(CastCue.BeaconSerial);
		CastCue.BeaconTargetPoint = CueTargetPoint;
		CastCue.BeaconTime = Now;
		NotifyOwnerNetUpdate();
	}
}

// ---------------------------------------------------------------- Authority timers & helpers

void UCalyxSupportComponent::EnsureAilmentTimerRunning()
{
	UWorld* World = GetWorld();
	if (!World || !HasOwnerAuthority())
	{
		return;
	}
	FTimerManager& Timers = World->GetTimerManager();
	if (!Timers.IsTimerActive(AilmentTimer))
	{
		Timers.SetTimer(
			AilmentTimer,
			this,
			&UCalyxSupportComponent::ServerTickAilments,
			CalyxSupportRules::AilmentTimerIntervalSec,
			true);
	}
}

void UCalyxSupportComponent::StopAilmentTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AilmentTimer);
	}
}

void UCalyxSupportComponent::StopCircleTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CircleTimer);
	}
}

void UCalyxSupportComponent::ServerTickAilments()
{
	if (!HasOwnerAuthority())
	{
		StopAilmentTimer();
		return;
	}

	ACalyxCharacter* OwnerChar = Cast<ACalyxCharacter>(GetOwner());
	if (!IsValid(OwnerChar) || !OwnerChar->Hunt || OwnerChar->Hunt->IsDefeated() || !OwnerChar->CanAct())
	{
		StopAilmentTimer();
		if (CalyxSupportRules::ResetStatusAndTimers(Status, AilmentTimers))
		{
			NotifyOwnerNetUpdate();
		}
		return;
	}

	const double Now = GetClockTime();
	const bool bInSafeAlcove = BellowBullRules::IsInArrivalAlcove(OwnerChar->GetActorLocation());
	const bool bProtected = OwnerChar->Hunt->IsInvulnerable() || bInSafeAlcove;

	const FCalSupportStatusRep PrevStatus = Status;
	int32 ShieldAbsorbed = 0;
	const int32 HpLoss = CalyxSupportRules::StepAilmentTicks(
		Status, AilmentTimers, Now, bProtected, OwnerChar->Hunt->Hp, ShieldAbsorbed);

	if (HpLoss > 0)
	{
		OwnerChar->Hunt->Hp = FMath::Max(CalyxSupportRules::AilmentMinRemainingHp, OwnerChar->Hunt->Hp - HpLoss);
		NotifyOwnerNetUpdate();
	}
	else if (ShieldAbsorbed > 0 || Status != PrevStatus)
	{
		NotifyOwnerNetUpdate();
	}

	if (!CalyxSupportRules::HasAnyAilment(Status, Now))
	{
		StopAilmentTimer();
	}
}

void UCalyxSupportComponent::ServerTickCircle()
{
	if (!HasOwnerAuthority())
	{
		StopCircleTimer();
		return;
	}

	ACalyxCharacter* Caster = Cast<ACalyxCharacter>(GetOwner());
	UWorld* World = GetWorld();
	const double Now = GetClockTime();

	if (!World || !IsValid(Caster) || !Caster->CanAct() || !Caster->GetController()
		|| Circle.RadiusCm <= 0.0f
		|| CircleTicksRemaining <= 0
		|| Now >= Circle.EndTime + CalyxSupportRules::TimeEpsilon
		|| CalyxRescue::IsInFoundry(Caster->GetActorLocation()) != bCircleInFoundry)
	{
		StopCircleTimer();
		CircleTicksRemaining = 0;
		if (CalyxSupportRules::ResetCircle(Circle))
		{
			NotifyOwnerNetUpdate();
		}
		return;
	}

	--CircleTicksRemaining;

	const FVector CircleOrigin = FVector(Circle.Center) + FVector(0.0, 0.0, 40.0);
	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate))
		{
			continue;
		}
		const FCalyxSupportTargetCheck Check = BuildTargetCheck(
			*Caster, *Candidate, CircleOrigin, Circle.RadiusCm, CalyxSupportRules::CircleMaxVerticalDeltaCm, true);
		if (!CalyxSupportRules::CanReceiveStandingAid(Check, true))
		{
			continue;
		}
		ApplyHeal(*Caster, *Candidate, CalyxWeapons::Mender().Circle.HealPerTick, CircleTickHealingScale, ECalAction::Circle, false, Now);
	}

	if (CircleTicksRemaining <= 0)
	{
		StopCircleTimer();
	}
}

int32 UCalyxSupportComponent::ApplyHeal(
	ACalyxCharacter& Caster,
	ACalyxCharacter& Patient,
	int32 BaseHeal,
	float CasterHealingScale,
	ECalAction Action,
	bool bCleansedBeforeHeal,
	double Now)
{
	if (!Patient.Hunt || Patient.Hunt->IsDefeated())
	{
		return 0;
	}
	const float TargetRecvMult = Patient.Support
		? CalyxSupportRules::HealingReceivedMultiplier(Patient.Support->Status, Now)
		: 1.0f;
	const int32 ScaledHeal = CalyxSupportRules::ComputeHealAmount(BaseHeal, CasterHealingScale, TargetRecvMult);
	const int32 Restored = CalyxSupportRules::ComputeEffectiveRestore(Patient.Hunt->Hp, UHuntPlayerComponent::MaxHp, ScaledHeal);
	if (Restored <= 0)
	{
		return 0;
	}

	Patient.Hunt->Hp += Restored;
	Patient.ForceNetUpdate();

	const bool bIsSelf = (&Patient == &Caster);
	if (CalyxSupportRules::ShouldRecordHealingThreat(Restored, bIsSelf))
	{
		CalyxThreat::RecordHealing(Caster, Patient, Restored, Action);
	}

	const FVector FxPoint = Patient.GetActorLocation() + FVector(0.0, 0.0, 56.0);
	const uint8 CleanseFlag = bCleansedBeforeHeal ? FCalyxSupportReceipt::FlagCleansed : 0u;
	if (Patient.Support)
	{
		Patient.Support->ClientSupportFeedback(Action, FxPoint, Restored, FCalyxSupportReceipt::FlagIncoming | CleanseFlag);
	}
	if (!bIsSelf)
	{
		ClientSupportFeedback(Action, FxPoint, Restored, CleanseFlag);
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("support_heal"), FString::Printf(
		TEXT("\"by\":\"%s\",\"to\":\"%s\",\"action\":%d,\"restored\":%d,\"hp\":%d"),
		*PlayerTag(&Caster), *PlayerTag(&Patient), static_cast<int32>(Action), Restored, Patient.Hunt->Hp));

	return Restored;
}

bool UCalyxSupportComponent::GrantBeaconToDowned(ACalyxCharacter& Caster, ACalyxCharacter& DownedAlly, float DurationSec, double Now)
{
	if (!DownedAlly.Support || !DownedAlly.Hunt || !DownedAlly.Hunt->IsDowned())
	{
		return false;
	}
	if (!CalyxSupportRules::ApplyBeacon(DownedAlly.Support->Status, DurationSec, Now))
	{
		return false;
	}
	DownedAlly.Support->NotifyOwnerNetUpdate();

	const FVector FxPoint = DownedAlly.GetActorLocation() + FVector(0.0, 0.0, 32.0);
	DownedAlly.Support->ClientSupportFeedback(
		ECalAction::Beacon, FxPoint, 0, FCalyxSupportReceipt::FlagIncoming | FCalyxSupportReceipt::FlagBeacon);
	if (&DownedAlly != &Caster)
	{
		ClientSupportFeedback(ECalAction::Beacon, FxPoint, 0, FCalyxSupportReceipt::FlagBeacon);
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("support_beacon"), FString::Printf(
		TEXT("\"by\":\"%s\",\"to\":\"%s\",\"kind\":\"downed\",\"dur\":%.2f"),
		*PlayerTag(&Caster), *PlayerTag(&DownedAlly), DurationSec));
	return true;
}

bool UCalyxSupportComponent::GrantShieldToStanding(
	ACalyxCharacter& Caster,
	ACalyxCharacter& Ally,
	float CasterHealingScale,
	float DurationSec,
	double Now)
{
	if (!Ally.Support || !Ally.Hunt || Ally.Hunt->IsDefeated())
	{
		return false;
	}
	const float TargetGainMult = CalyxSupportRules::ShieldGainMultiplier(Ally.Support->Status, Now);
	const int32 ShieldVal = CalyxSupportRules::ComputeShieldAmount(CalyxSupportRules::BeaconBaseShield, CasterHealingScale, TargetGainMult);
	if (!CalyxSupportRules::ApplyShield(Ally.Support->Status, ShieldVal, DurationSec, Now))
	{
		return false;
	}
	Ally.Support->NotifyOwnerNetUpdate();

	const FVector FxPoint = Ally.GetActorLocation() + FVector(0.0, 0.0, 56.0);
	Ally.Support->ClientSupportFeedback(
		ECalAction::Beacon, FxPoint, ShieldVal, FCalyxSupportReceipt::FlagIncoming | FCalyxSupportReceipt::FlagShielded);
	if (&Ally != &Caster)
	{
		ClientSupportFeedback(ECalAction::Beacon, FxPoint, ShieldVal, FCalyxSupportReceipt::FlagShielded);
	}

	FCalyxTelemetry::Event(GetWorld(), TEXT("support_beacon"), FString::Printf(
		TEXT("\"by\":\"%s\",\"to\":\"%s\",\"kind\":\"shield\",\"amt\":%d,\"dur\":%.2f"),
		*PlayerTag(&Caster), *PlayerTag(&Ally), ShieldVal, DurationSec));
	return true;
}

ACalyxCharacter* UCalyxSupportComponent::FindNearestStandingAllyNear(
	const ACalyxCharacter& Caster,
	const FVector& Anchor,
	float MaxRangeCm,
	bool bInFoundry) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	ACalyxCharacter* Best = nullptr;
	double BestDistSq = FMath::Square(static_cast<double>(MaxRangeCm));
	const FVector AnchorOrigin = Anchor + FVector(0.0, 0.0, 32.0);

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate) || !Candidate->Hunt || Candidate->Hunt->IsDefeated())
		{
			continue;
		}
		if (CalyxRescue::IsInFoundry(Candidate->GetActorLocation()) != bInFoundry)
		{
			continue;
		}
		const FCalyxSupportTargetCheck Check = BuildTargetCheck(
			Caster, *Candidate, AnchorOrigin, MaxRangeCm, CalyxSupportRules::CircleMaxVerticalDeltaCm, true);
		if (!CalyxSupportRules::CanReceiveStandingAid(Check, true))
		{
			continue;
		}
		const double DistSq = FVector::DistSquared2D(Anchor, Candidate->GetActorLocation());
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Candidate;
		}
	}
	return Best;
}

ACalyxCharacter* UCalyxSupportComponent::FindNearestDownedAllyNear(
	const ACalyxCharacter& Caster,
	const FVector& Anchor,
	float MaxRangeCm,
	bool bInFoundry) const
{
	const UWorld* World = GetWorld();
	if (!World || !bInFoundry)
	{
		return nullptr;
	}
	ACalyxCharacter* Best = nullptr;
	double BestDistSq = FMath::Square(static_cast<double>(MaxRangeCm));
	const FVector AnchorOrigin = Anchor + FVector(0.0, 0.0, 32.0);

	for (TActorIterator<ACalyxCharacter> It(World); It; ++It)
	{
		ACalyxCharacter* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == &Caster || !Candidate->Hunt || !Candidate->Hunt->IsDowned())
		{
			continue;
		}
		const FCalyxSupportTargetCheck Check = BuildTargetCheck(
			Caster, *Candidate, AnchorOrigin, MaxRangeCm, CalyxSupportRules::CircleMaxVerticalDeltaCm, true);
		if (!CalyxSupportRules::CanReceiveBeacon(Check))
		{
			continue;
		}
		const double DistSq = FVector::DistSquared2D(Anchor, Candidate->GetActorLocation());
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Candidate;
		}
	}
	return Best;
}

FCalyxSupportTargetCheck UCalyxSupportComponent::BuildTargetCheck(
	const ACalyxCharacter& Caster,
	const ACalyxCharacter& Candidate,
	const FVector& ReferenceOrigin,
	float MaxRangeCm,
	float MaxVerticalDeltaCm,
	bool bCheckLOS) const
{
	FCalyxSupportTargetCheck Check;
	Check.bSameActor = (&Caster == &Candidate);
	Check.bCasterCanAct = Caster.CanAct() && Caster.GetController() != nullptr;
	Check.bTargetEnteredWorld = CalyxCombatStats::AllowsPlay(&Candidate);
	Check.bTargetConnected = Candidate.GetController() != nullptr;

	if (const ACalyxPlayerState* PS = Candidate.GetPlayerState<ACalyxPlayerState>())
	{
		Check.bTargetAway = PS->IsAway() || PS->IsInactive();
	}

	Check.bAllied = Check.bSameActor || CalyxAid::Allied(&Caster, &Candidate);
	Check.bSameFoundrySide = (CalyxRescue::IsInFoundry(Caster.GetActorLocation()) == CalyxRescue::IsInFoundry(Candidate.GetActorLocation()));
	Check.bTargetAlive = Candidate.Hunt != nullptr && !Candidate.Hunt->IsDefeated();
	Check.bTargetDowned = Candidate.Hunt != nullptr && Candidate.Hunt->IsDowned();

	const FVector CandLoc = Candidate.GetActorLocation();
	const double DistSq2D = FVector::DistSquared2D(ReferenceOrigin, CandLoc);
	const double DeltaZ = FMath::Abs(CandLoc.Z - ReferenceOrigin.Z);
	Check.bInRange = (DistSq2D <= FMath::Square(static_cast<double>(MaxRangeCm)))
		&& (DeltaZ <= static_cast<double>(MaxVerticalDeltaCm));

	if (!bCheckLOS)
	{
		Check.bHasLineOfSight = true;
	}
	else if (Check.bInRange)
	{
		const FVector CandCenter = CandLoc + FVector(0.0, 0.0, Check.bTargetDowned ? 18.0 : 42.0);
		Check.bHasLineOfSight = HasSupportLineOfSight(ReferenceOrigin, CandCenter, &Caster, &Candidate);
	}
	return Check;
}

bool UCalyxSupportComponent::HasSupportLineOfSight(
	const FVector& From,
	const FVector& To,
	const AActor* IgnoreA,
	const AActor* IgnoreB) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxSupportLOS), false);
	if (IgnoreA)
	{
		Params.AddIgnoredActor(IgnoreA);
	}
	if (IgnoreB && IgnoreB != IgnoreA)
	{
		Params.AddIgnoredActor(IgnoreB);
	}

	FHitResult Hit;
	for (int32 Attempt = 0; Attempt < MaxSupportLosSkips; ++Attempt)
	{
		if (!World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params))
		{
			return true;
		}
		if (IsMachineBlockerIgnoredForSupportLOS(Hit.GetActor()))
		{
			Params.AddIgnoredActor(Hit.GetActor());
			continue;
		}
		return false;
	}
	return false;
}

FVector UCalyxSupportComponent::ResolveCirclePlacement(const ACalyxCharacter& Caster, float CastRangeCm) const
{
	const UWorld* World = GetWorld();
	float HalfHeight = CalyxRescue::DefaultCapsuleHalfHeightCm;
	if (const UCapsuleComponent* Capsule = Caster.GetCapsuleComponent())
	{
		HalfHeight = FMath::Max(20.0f, Capsule->GetScaledCapsuleHalfHeight());
	}
	const FVector FallbackGround = Caster.GetActorLocation() - FVector(0.0, 0.0, HalfHeight);
	if (!World)
	{
		return FallbackGround;
	}

	const bool bCasterInFoundry = CalyxRescue::IsInFoundry(Caster.GetActorLocation());
	const FVector Eye = Caster.GetActorLocation() + FVector(0.0, 0.0, 52.0);
	const FVector AimDir = Caster.GetControlRotation().Vector().GetSafeNormal();
	const FVector TraceEnd = Eye + AimDir * CastRangeCm;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CalyxCirclePlace), false, &Caster);
	FVector ProbePoint = TraceEnd;
	FHitResult AimHit;

	for (int32 Attempt = 0; Attempt < MaxSupportLosSkips; ++Attempt)
	{
		if (!World->LineTraceSingleByChannel(AimHit, Eye, TraceEnd, ECC_Visibility, Params))
		{
			break;
		}
		if (IsMachineBlockerIgnoredForSupportLOS(AimHit.GetActor()))
		{
			Params.AddIgnoredActor(AimHit.GetActor());
			continue;
		}
		if (AimHit.ImpactNormal.Z >= 0.6f)
		{
			if (CalyxRescue::IsInFoundry(AimHit.ImpactPoint) == bCasterInFoundry)
			{
				return AimHit.ImpactPoint;
			}
			return FallbackGround;
		}
		// Wall hit: step slightly back before dropping vertically to the floor.
		ProbePoint = AimHit.ImpactPoint + AimHit.ImpactNormal * 36.0;
		break;
	}

	FHitResult FloorHit;
	FCollisionQueryParams FloorParams(SCENE_QUERY_STAT(CalyxCircleFloor), false, &Caster);
	const FVector FloorStart(ProbePoint.X, ProbePoint.Y, FMath::Max(ProbePoint.Z, Eye.Z) + 180.0);
	const FVector FloorEnd(ProbePoint.X, ProbePoint.Y, Caster.GetActorLocation().Z - 360.0);
	if (World->LineTraceSingleByObjectType(
		FloorHit, FloorStart, FloorEnd, FCollisionObjectQueryParams(ECC_WorldStatic), FloorParams))
	{
		if (FloorHit.ImpactNormal.Z >= 0.6f
			&& CalyxRescue::IsInFoundry(FloorHit.ImpactPoint) == bCasterInFoundry
			&& FVector::Dist2D(Caster.GetActorLocation(), FloorHit.ImpactPoint) <= CastRangeCm + 120.0
			&& HasSupportLineOfSight(Eye, FloorHit.ImpactPoint + FVector(0.0, 0.0, 40.0), &Caster, nullptr))
		{
			return FloorHit.ImpactPoint;
		}
	}

	return FallbackGround;
}

// ---------------------------------------------------------------- Cosmetic client cues & RepNotifies

void UCalyxSupportComponent::ClientSupportFeedback_Implementation(
	ECalAction Action,
	FVector_NetQuantize At,
	int32 Amount,
	uint8 Flags)
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	PushLocalReceipt(Action, FVector(At), Amount, Flags);
}

void UCalyxSupportComponent::PushLocalReceipt(ECalAction Action, const FVector& At, int32 Amount, uint8 Flags)
{
	if (Receipts.Num() >= MaxSupportReceipts)
	{
		Receipts.RemoveAt(0, 1, EAllowShrinking::No);
	}
	const float LocalTime = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds()) : 0.0f;
	Receipts.Add(FCalyxSupportReceipt{ ++ReceiptSerial, Action, At, Amount, Flags, LocalTime });
}

void UCalyxSupportComponent::OnRep_Status()
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	const double Now = GetClockTime();
	// Late-join safety: only trigger transient cues when timestamps are fresh.
	if (Status.CleanseSerial != LastSeenCleanseSerial)
	{
		LastSeenCleanseSerial = Status.CleanseSerial;
		// Presentation hook: UCalyxBattleFx / UHuntSoundComponent can also poll CleanseCueSerial()/CleanseCueAge().
		(void)CalyxSupportRules::IsCueFresh(Status.LastCleanseTime, Now);
	}
	if (Status.ShieldAbsorbSerial != LastSeenAbsorbSerial)
	{
		LastSeenAbsorbSerial = Status.ShieldAbsorbSerial;
		(void)CalyxSupportRules::IsCueFresh(Status.LastShieldAbsorbTime, Now);
	}
}

void UCalyxSupportComponent::OnRep_Circle()
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	LastSeenCircleSerial = Circle.Serial;
}

void UCalyxSupportComponent::OnRep_Beam()
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	LastSeenBeamSerial = Beam.Serial;
}

void UCalyxSupportComponent::OnRep_CastCue()
{
	if (IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	const double Now = GetClockTime();
	if (CastCue.PurgeSerial != LastSeenPurgeSerial)
	{
		LastSeenPurgeSerial = CastCue.PurgeSerial;
		(void)CalyxSupportRules::IsCueFresh(CastCue.PurgeTime, Now);
	}
	if (CastCue.BeaconSerial != LastSeenBeaconSerial)
	{
		LastSeenBeaconSerial = CastCue.BeaconSerial;
		(void)CalyxSupportRules::IsCueFresh(CastCue.BeaconTime, Now);
	}
}
