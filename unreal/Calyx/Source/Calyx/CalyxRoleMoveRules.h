#pragma once

#include "CoreMinimal.h"
#include "BellowBullRules.h"
#include "CalyxRescue.h"
#include "CalyxWeaponData.h"

/**
 * Pure, engine-lightweight authoritative rules, geometry checks, arena/alcove safety guards,
 * and bounded spec builders for Part 8 offensive/mark moves (Shock-Maul, Pulse Staff, Mender offensive).
 *
 * Strictly independent of UWorld, AActor, visuals, and replication so both CalyxRoleMoves.inl
 * (included in CalyxStrikes.cpp) and headless automation tests (CalyxRoleMovesTests.cpp)
 * execute identical single-source-of-truth logic.
 */
namespace CalyxRoleMoveRules
{
	// ---- Safe distance, vertical, sweep, and timing bounds (cm, seconds) ----
	inline constexpr float DefaultRangedBoltRangeCm = 5200.f;
	inline constexpr float DefaultLobRangeCm = 4200.f;
	inline constexpr float DefaultMenderRangeCm = 4800.f;
	inline constexpr float DefaultMarkRangeCm = 2800.f;
	inline constexpr float DefaultBeamRangeCm = 2200.f;
	inline constexpr float DefaultNovaRangeCm = 2000.f;

	inline constexpr float MaxMeleeDeltaZCm = 185.f;
	inline constexpr float MaxAreaDeltaZCm = 220.f;
	inline constexpr float MaxPoolDeltaZCm = 185.f;
	inline constexpr float AreaCenterRangeSlackCm = 180.f;

	inline constexpr float MeleeAimSweepRadiusCm = 22.f;
	inline constexpr float MeleeBodySweepRadiusCm = 18.f;
	inline constexpr float BoltSweepRadiusCm = 10.f;
	inline constexpr float TetherSweepRadiusCm = 14.f;
	inline constexpr float MarkSweepRadiusCm = 18.f;
	inline constexpr float MinBeamSweepRadiusCm = 12.f;
	inline constexpr float MaxBeamSweepRadiusCm = 85.f;
	inline constexpr int32 MaxBeamPiercedTargets = 24;

	inline constexpr float MinProjectileFlightSec = 0.025f;
	inline constexpr float MaxProjectileFlightSec = 3.5f;
	inline constexpr float MinBlazePoolIntervalSec = 0.25f; // Never allows per-frame damage ticks.
	inline constexpr int32 MaxBlazePoolTicks = 12;
	inline constexpr float DefaultMinChargeDamageFraction = 0.50f;
	inline constexpr float DefaultDummyWeakCrit = 1.75f;

	/** True for the exact 14 Part 8 offensive/mark actions owned by CalyxRoleMoves::Resolve. */
	inline bool IsMoveOwnerAction(ECalAction Action)
	{
		switch (Action)
		{
		case ECalAction::MaulSwing:
		case ECalAction::MaulSmash:
		case ECalAction::Cleave:
		case ECalAction::Whirlwind:
		case ECalAction::Leap:
		case ECalAction::Overdrive:
		case ECalAction::PulseBolt:
		case ECalAction::PulseLob:
		case ECalAction::Blaze:
		case ECalAction::Tether:
		case ECalAction::Nova:
		case ECalAction::Beam:
		case ECalAction::MenderBolt:
		case ECalAction::Mark:
			return true;
		default:
			return false;
		}
	}

	/** True for the 4 Mender support actions routed to UCalyxSupportComponent::Resolve. */
	inline bool IsSupportAction(ECalAction Action)
	{
		switch (Action)
		{
		case ECalAction::HealBeam:
		case ECalAction::Circle:
		case ECalAction::Purge:
		case ECalAction::Beacon:
			return true;
		default:
			return false;
		}
	}

	/** True for Shock-Maul offensive actions that benefit from Overdrive shock empowerment. */
	inline bool IsMaulOffensiveAction(ECalAction Action)
	{
		switch (Action)
		{
		case ECalAction::MaulSwing:
		case ECalAction::MaulSmash:
		case ECalAction::Cleave:
		case ECalAction::Whirlwind:
		case ECalAction::Leap:
			return true;
		default:
			return false;
		}
	}

	/** Clamps ChargeAlpha/DrawAlpha safely into [0..1]; non-finite values return 0. */
	inline float SanitizeChargeAlpha(float Alpha)
	{
		if (!FMath::IsFinite(Alpha))
		{
			return 0.0f;
		}
		return FMath::Clamp(Alpha, 0.0f, 1.0f);
	}

	/** Fallback monotonic charge damage interpolation when table evaluator is not used directly. */
	inline int32 EvalChargedDamage(int32 FullChargeDamage, float ChargeAlpha, float MinFraction = DefaultMinChargeDamageFraction)
	{
		if (FullChargeDamage <= 0)
		{
			return 0;
		}
		const float SafeMin = FMath::IsFinite(MinFraction) ? FMath::Clamp(MinFraction, 0.1f, 1.0f) : DefaultMinChargeDamageFraction;
		const float T = SanitizeChargeAlpha(ChargeAlpha);
		const float Scale = FMath::Lerp(SafeMin, 1.0f, T);
		return FMath::Max(1, FMath::RoundToInt(static_cast<float>(FullChargeDamage) * Scale));
	}

	/** Adds Maul Overdrive flat bonus shock damage when Overdrive is active. */
	inline int32 ApplyOverdriveBonus(int32 BaseDamage, bool bOverdriveActive, int32 BonusShockDamage)
	{
		if (BaseDamage <= 0)
		{
			return 0;
		}
		return bOverdriveActive && BonusShockDamage > 0 ? BaseDamage + BonusShockDamage : BaseDamage;
	}

	/** True when both world points are finite and on the same side of the Foundry threshold. */
	inline bool AreInSameCombatSpace(const FVector& PointA, const FVector& PointB)
	{
		if (PointA.ContainsNaN() || PointB.ContainsNaN())
		{
			return false;
		}
		return CalyxRescue::IsInFoundry(PointA) == CalyxRescue::IsInFoundry(PointB);
	}

	/**
	 * True when an attacker or AoE origin is legally inside a Bellow-Bull's Foundry yard
	 * and strictly outside the safe arrival alcove (cannot attack or cast out from safety).
	 */
	inline bool CanEngageFoundryActor(const FVector& SourceLoc, const FVector& ArenaCenter = BellowBullRules::DefaultArenaCenter())
	{
		if (SourceLoc.ContainsNaN() || ArenaCenter.ContainsNaN())
		{
			return false;
		}
		return BellowBullRules::IsInFoundryYard(SourceLoc, ArenaCenter)
			&& !BellowBullRules::IsInArrivalAlcove(SourceLoc, ArenaCenter);
	}

	/**
	 * Validates that a targeted area center (PulseLob, Blaze pool, Cryo Nova) is finite,
	 * within bounded cast distance of CasterLoc, on the same side of the Foundry threshold,
	 * and neither CasterLoc nor AreaCenter sits inside the Foundry safe arrival alcove.
	 */
	inline bool IsAreaCenterSafeForCaster(
		const FVector& CasterLoc,
		const FVector& AreaCenter,
		float MaxCastRangeCm,
		const FVector& FoundryArenaCenter = BellowBullRules::DefaultArenaCenter())
	{
		if (CasterLoc.ContainsNaN() || AreaCenter.ContainsNaN() || !FMath::IsFinite(MaxCastRangeCm) || MaxCastRangeCm <= 0.f)
		{
			return false;
		}
		if (!AreInSameCombatSpace(CasterLoc, AreaCenter))
		{
			return false;
		}
		const double MaxDist = static_cast<double>(MaxCastRangeCm + AreaCenterRangeSlackCm);
		if (FVector::DistSquared(CasterLoc, AreaCenter) > MaxDist * MaxDist)
		{
			return false;
		}
		if (CalyxRescue::IsInFoundry(CasterLoc))
		{
			if (!CanEngageFoundryActor(CasterLoc, FoundryArenaCenter) || !CanEngageFoundryActor(AreaCenter, FoundryArenaCenter))
			{
				return false;
			}
		}
		return true;
	}

	/** Pure horizontal cone check matching melee strike conventions (point-blank body overlap allowed). */
	inline bool IsWithinHorizontalCone(
		const FVector& Origin,
		const FVector& Forward2D,
		const FVector& TargetCenter,
		float TargetRadiusCm,
		float ReachCm,
		float HalfAngleDeg,
		float MaxDeltaZCm = MaxMeleeDeltaZCm)
	{
		if (Origin.ContainsNaN() || Forward2D.ContainsNaN() || TargetCenter.ContainsNaN())
		{
			return false;
		}
		if (!FMath::IsFinite(ReachCm) || ReachCm <= 0.f || !FMath::IsFinite(HalfAngleDeg) || HalfAngleDeg <= 0.f)
		{
			return false;
		}
		const FVector Fwd = Forward2D.GetSafeNormal2D();
		if (Fwd.IsNearlyZero())
		{
			return false;
		}
		const float SafeTargetRadius = FMath::Max(0.f, FMath::IsFinite(TargetRadiusCm) ? TargetRadiusCm : 0.f);
		const FVector Offset = TargetCenter - Origin;
		if (FMath::Abs(Offset.Z) > static_cast<double>(FMath::Max(0.f, MaxDeltaZCm)))
		{
			return false;
		}
		const double Dist2D = Offset.Size2D();
		if (Dist2D > static_cast<double>(ReachCm + SafeTargetRadius))
		{
			return false;
		}
		if (Dist2D <= static_cast<double>(SafeTargetRadius))
		{
			return true;
		}
		const double CosHalf = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(HalfAngleDeg, 0.1f, 180.f)));
		const FVector OffsetDir2D = Offset.GetSafeNormal2D();
		return FVector::DotProduct(OffsetDir2D, Fwd) >= CosHalf;
	}

	/** Pure cylindrical AoE check (horizontal distance <= AreaRadius + TargetRadius, bounded |DeltaZ|). */
	inline bool IsWithinCylinderArea(
		const FVector& Center,
		const FVector& TargetCenter,
		float TargetRadiusCm,
		float AreaRadiusCm,
		float MaxDeltaZCm = MaxAreaDeltaZCm)
	{
		if (Center.ContainsNaN() || TargetCenter.ContainsNaN() || !FMath::IsFinite(AreaRadiusCm) || AreaRadiusCm <= 0.f)
		{
			return false;
		}
		const float SafeTargetRadius = FMath::Max(0.f, FMath::IsFinite(TargetRadiusCm) ? TargetRadiusCm : 0.f);
		const FVector Offset = TargetCenter - Center;
		if (FMath::Abs(Offset.Z) > static_cast<double>(FMath::Max(0.f, MaxDeltaZCm)))
		{
			return false;
		}
		const double Limit = static_cast<double>(AreaRadiusCm + SafeTargetRadius);
		return Offset.SizeSquared2D() <= Limit * Limit;
	}

	/**
	 * Guard preventing a lingering ground pool (Blaze Bomb) from damaging a machine that died
	 * and respawned/reset at the same spawn point (Epoch incremented since pool deployment/first sight).
	 */
	inline bool IsEpochAllowedForPool(uint32 CurrentEpoch, bool bSeenBefore, uint32 SeenEpoch)
	{
		if (CurrentEpoch == 0u)
		{
			return false;
		}
		return !bSeenBefore || CurrentEpoch == SeenEpoch;
	}

	/** Safe bounded projectile flight time for delayed arrival timers. */
	inline float ComputeFlightSeconds(float DistanceCm, float SpeedCmPerSec)
	{
		if (!FMath::IsFinite(DistanceCm) || !FMath::IsFinite(SpeedCmPerSec) || SpeedCmPerSec <= 1.f)
		{
			return MinProjectileFlightSec;
		}
		const float ClampedDist = FMath::Max(0.f, DistanceCm);
		return FMath::Clamp(ClampedDist / SpeedCmPerSec, MinProjectileFlightSec, MaxProjectileFlightSec);
	}

	/** Bounded authoritative specification for a deployed Blaze Bomb fire ground pool. */
	struct FBlazePoolSpec
	{
		float RadiusCm = 400.f;
		float MaxCastRangeCm = DefaultLobRangeCm;
		float SpeedCmPerSec = 2800.f;
		int32 TickDamage = 14;
		float IntervalSec = 0.8f;
		int32 TickCount = 5;
		float DurationSec = 4.0f;
	};

	inline FBlazePoolSpec ComputeBlazePoolSpec(const FCalMove& Move, const FCalPulseBlaze& BlazeTuning)
	{
		FBlazePoolSpec Spec;
		Spec.RadiusCm = (FMath::IsFinite(Move.RadiusCm) && Move.RadiusCm > 0.f) ? FMath::Clamp(Move.RadiusCm, 80.f, 1200.f) : 400.f;
		Spec.MaxCastRangeCm = (FMath::IsFinite(Move.ReachCm) && Move.ReachCm > 0.f) ? FMath::Clamp(Move.ReachCm, 400.f, 6000.f) : DefaultLobRangeCm;
		Spec.SpeedCmPerSec = (FMath::IsFinite(Move.SpeedCmPerSec) && Move.SpeedCmPerSec > 0.f) ? FMath::Clamp(Move.SpeedCmPerSec, 400.f, 8000.f) : 2800.f;

		const int32 RawTickDamage = BlazeTuning.PoolTickDamage > 0
			? BlazeTuning.PoolTickDamage
			: (Move.BurnDamage > 0 ? Move.BurnDamage : FMath::Max(1, Move.Damage / 2));
		Spec.TickDamage = FMath::Max(0, RawTickDamage);

		const float RawInterval = (FMath::IsFinite(BlazeTuning.PoolTickIntervalSec) && BlazeTuning.PoolTickIntervalSec > 0.f)
			? BlazeTuning.PoolTickIntervalSec
			: ((FMath::IsFinite(Move.BurnIntervalSec) && Move.BurnIntervalSec > 0.f) ? Move.BurnIntervalSec : 0.8f);
		Spec.IntervalSec = FMath::Max(MinBlazePoolIntervalSec, RawInterval);

		const int32 RawTicks = BlazeTuning.PoolTicks > 0
			? BlazeTuning.PoolTicks
			: (Move.BurnTicks > 0
				? Move.BurnTicks
				: ((FMath::IsFinite(Move.FieldDurationSec) && Move.FieldDurationSec > 0.f)
					? FMath::FloorToInt(Move.FieldDurationSec / Spec.IntervalSec)
					: 5));
		Spec.TickCount = FMath::Clamp(RawTicks, 1, MaxBlazePoolTicks);

		const float ImpliedDuration = Spec.IntervalSec * static_cast<float>(Spec.TickCount);
		Spec.DurationSec = (FMath::IsFinite(Move.FieldDurationSec) && Move.FieldDurationSec > 0.f)
			? FMath::Max(Move.FieldDurationSec, ImpliedDuration)
			: ImpliedDuration;
		return Spec;
	}

	/** Bounded authoritative specification for one Overload Beam swept piercing pulse. */
	struct FBeamSpec
	{
		float RangeCm = DefaultBeamRangeCm;
		float SweepRadiusCm = 42.5f; // Half of 85 cm full corridor width.
		int32 MaxPiercedTargets = MaxBeamPiercedTargets;
	};

	inline FBeamSpec ComputeBeamSpec(const FCalMove& Move, const FCalPulseBeam& BeamTuning)
	{
		FBeamSpec Spec;
		const float RawRange = (FMath::IsFinite(BeamTuning.RangeCm) && BeamTuning.RangeCm > 0.f)
			? BeamTuning.RangeCm
			: ((FMath::IsFinite(Move.ReachCm) && Move.ReachCm > 0.f) ? Move.ReachCm : DefaultBeamRangeCm);
		Spec.RangeCm = FMath::Clamp(RawRange, 300.f, 6000.f);

		const float RawWidth = (FMath::IsFinite(BeamTuning.WidthCm) && BeamTuning.WidthCm > 0.f)
			? BeamTuning.WidthCm
			: ((FMath::IsFinite(Move.RadiusCm) && Move.RadiusCm > 0.f) ? Move.RadiusCm : 85.f);
		Spec.SweepRadiusCm = FMath::Clamp(RawWidth * 0.5f, MinBeamSweepRadiusCm, MaxBeamSweepRadiusCm);
		Spec.MaxPiercedTargets = MaxBeamPiercedTargets;
		return Spec;
	}
}
