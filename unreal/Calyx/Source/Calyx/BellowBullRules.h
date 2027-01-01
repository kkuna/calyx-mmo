#pragma once

#include "CoreMinimal.h"

/**
 * Pure headless combat rules, scaling, geometry, threat, and attack selection for
 * the Part 5 Alpha Bellow-Bull mini-boss.
 *
 * Strictly independent of UWorld, AActor, visuals, and art headers (BullPose.h / UBullRig).
 * All angles are degrees in actor-local horizontal space (+X forward, +Y right, +yaw right).
 * All distances are centimetres; all durations are seconds.
 */
namespace BellowBullRules
{
	// ---- Foundry yard layout (same UWorld, circular flat yard far from Emerald Reach) ----
	inline constexpr double ArenaCenterX = 180000.0;
	inline constexpr double HomeOffsetX = 500.0;
	inline constexpr double ArrivalOffsetX = -2240.0;

	inline FVector DefaultArenaCenter() { return FVector(ArenaCenterX, 0.0, 0.0); }
	inline FVector HomeOffset() { return FVector(HomeOffsetX, 0.0, 0.0); }
	inline FVector ArrivalOffset() { return FVector(ArrivalOffsetX, 0.0, 0.0); }

	inline constexpr float ArenaRadiusCm = 2900.f;
	inline constexpr float PursuitRadiusCm = 2350.f;
	inline constexpr float HomeYawDeg = 180.f;
	inline constexpr float ArrivalAlcoveRadiusCm = 450.f;
	inline constexpr float ArrivalAlcoveMaxLocalX = -1820.f;
	inline constexpr float AutoAggroRadiusCm = 1050.f;
	inline constexpr float YardMaxDeltaZCm = 600.f;
	inline constexpr float BodyRadiusCm = 150.f;

	// ---- Breakable & weakpoint part indices (matching BullPose.h) ----
	inline constexpr int32 LeftValvePart = 0;   // -Y side, breakable (bit 0 = 0x01)
	inline constexpr int32 RightValvePart = 1;  // +Y side, breakable (bit 1 = 0x02)
	inline constexpr int32 ThroatPart = 2;      // copper throat, unbreakable weakpoint
	inline constexpr int32 PartCount = 3;

	inline constexpr uint8 LeftValveBit = 1u << 0;
	inline constexpr uint8 RightValveBit = 1u << 1;
	inline constexpr uint8 BothValvesMask = LeftValveBit | RightValveBit;

	inline constexpr float ValveCritMultiplier = 1.75f;
	inline constexpr float ThroatCritMultiplier = 2.0f;
	inline constexpr float TearPartDamageMultiplier = 2.0f;

	// ---- Pose-aligned phase durations (seconds) ----
	inline constexpr float ChargeDurationSec = 1.6f;
	inline constexpr float VentDurationSec = 2.4f;
	inline constexpr float BraceDurationSec = 1.2f;
	inline constexpr float RushMaxDurationSec = 1.6f;
	inline constexpr float RushMinDurationSec = 0.35f;
	inline constexpr float HeaveDurationSec = 1.1f;
	inline constexpr float SmashDurationSec = 0.9f;
	inline constexpr float SmashImpactFraction = 0.25f; // 0.225s into Smash (matches Bull::SmashLands)
	inline constexpr float PressureDurationSec = 2.4f;
	inline constexpr float StaggerBreakDurationSec = 3.2f;
	inline constexpr float DownDurationSec = 2.6f;
	inline constexpr float ResetDelaySec = 25.0f;

	inline constexpr float RecoverNormalSec = 1.35f;
	inline constexpr float RecoverEnragedSec = 1.05f;   // both valves gone -> faster ram pressure
	inline constexpr float RecoverPressureSec = 1.55f;

	// ---- Disengage, wipe, and 12s reconnect-hold tolerances ----
	inline constexpr float WipeResetGraceSec = 3.5f;
	inline constexpr float AwayResetGraceSec = 6.0f;
	inline constexpr float ThreatHoldGraceSec = 13.0f;  // covers full 12s guest seat reservation
	inline constexpr float ShockStunCooldownSec = 12.0f;
	inline constexpr float HurtFlinchSec = 0.26f;

	// ---- Attack geometry & kinematics ----
	inline constexpr float SweepLengthCm = 1100.f;
	inline constexpr float SweepMaxAngleDeg = 55.f;
	inline constexpr float SweepHalfWidthDeg = 9.f;
	inline constexpr float VentActiveStart01 = 0.02f;
	inline constexpr float VentActiveEnd01 = 0.96f;
	inline constexpr float VentHitIntervalSec = 0.55f;
	inline constexpr int32 VentMaxHitsPerCast = 2;

	inline constexpr float RushSpeedCmPerSec = 900.f;
	inline constexpr float RushMaxLengthCm = RushSpeedCmPerSec * RushMaxDurationSec; // 1440 cm
	inline constexpr float RushMinLengthCm = 360.f;
	inline constexpr float RushHalfWidthCm = 180.f;
	inline constexpr float RushBodyFrontPadCm = 165.f;
	inline constexpr float RushBodyBackPadCm = 120.f;

	inline constexpr float SmashForwardOffsetCm = 110.f;
	inline constexpr float SmashRadiusCm = 480.f;

	inline constexpr float PressureRadiusCm = 460.f;

	inline constexpr float MaxAttackDeltaZCm = 240.f;
	inline constexpr float PursueSpeedCmPerSec = 390.f;
	inline constexpr float ReturnSpeedCmPerSec = 280.f;
	inline constexpr float PursueTurnDegPerSec = 190.f;
	inline constexpr float RecoverTurnDegPerSec = 115.f;
	inline constexpr float MinStandoffCm = 240.f;

	// ---- Scaling & non-lethal base damages (player MaxHp = 100) ----
	inline constexpr int32 BossLevel = 6;
	inline constexpr int32 MaxPlayers = 20;
	inline constexpr int32 SoloHp = 6000;
	inline constexpr int32 HpPerExtraPlayer = 3800;
	inline constexpr int32 HpPerGroupPlayer = 1400; // extra per player past 4
	inline constexpr float ValveHpRatio = 0.22f;
	inline constexpr int32 ValveMinHp = 260;

	inline constexpr int32 MaxNonLethalSingleHit = 58; // strictly below 100 player HP
	inline constexpr int32 BaseSweepTickDamage = 24;
	inline constexpr int32 BaseRushDamage = 34;
	inline constexpr int32 BaseSmashDamage = 40;
	inline constexpr int32 BasePressureSoloContained = 24;
	inline constexpr int32 BasePressureGroupPool = 56;
	inline constexpr int32 BasePressurePartialMax = 48;
	inline constexpr int32 BasePressurePartialMin = 28;
	inline constexpr int32 BasePressureUnsoaked = 46;

	inline constexpr float TauntThreatBonus = 220.f;
	inline constexpr float LungeThreatMultiplier = 1.5f;
	inline constexpr float StickyHysteresisRatio = 0.10f;

	// ---- Attack cooldowns (seconds) ----
	inline constexpr float SweepCooldownIntactSec = 7.5f;
	inline constexpr float SweepCooldownOneValveSec = 9.5f;
	inline constexpr float RushCooldownNormalSec = 8.0f;
	inline constexpr float RushCooldownEnragedSec = 4.2f;
	inline constexpr float SmashCooldownNormalSec = 6.5f;
	inline constexpr float SmashCooldownEnragedSec = 5.5f;
	inline constexpr float PressureInitialDelaySec = 7.0f;
	inline constexpr float PressureCooldownSec = 15.0f;

	// ---- Scaling helpers ----

	inline int32 ScaleMaxHp(int32 PlayerCount)
	{
		const int32 N = FMath::Clamp(PlayerCount, 1, MaxPlayers);
		return SoloHp
			+ (N - 1) * HpPerExtraPlayer
			+ FMath::Max(0, N - 4) * HpPerGroupPlayer;
	}

	inline int32 ScaleValveHp(int32 ScaledMaxHp)
	{
		if (ScaledMaxHp <= 0)
		{
			return 0;
		}
		return FMath::Max(ValveMinHp, FMath::RoundToInt(static_cast<float>(ScaledMaxHp) * ValveHpRatio));
	}

	/**
	 * Grows a health pool when additional players join without undoing either
	 * absolute damage dealt or proportional health lost. Never kills or overheals.
	 */
	inline int32 ScalePoolPreservingDamage(int32 OldHp, int32 OldMax, int32 NewMax)
	{
		if (NewMax <= 0)
		{
			return 0;
		}
		if (OldMax <= 0 || OldHp >= OldMax)
		{
			return NewMax;
		}
		if (OldHp <= 0)
		{
			return 0;
		}
		const int32 OldDamage = FMath::Max(0, OldMax - OldHp);
		const int32 ProportionalDamage = FMath::FloorToInt(
			static_cast<double>(OldDamage) * static_cast<double>(NewMax) / static_cast<double>(OldMax));
		const int32 PreservedDamage = FMath::Max(OldDamage, ProportionalDamage);
		return FMath::Clamp(NewMax - PreservedDamage, 1, NewMax);
	}

	/** Smooth, gentle 1.0x (solo) .. 1.20x (20p) boss damage scaling. */
	inline float DamageScale(int32 PlayerCount)
	{
		const int32 N = FMath::Clamp(PlayerCount, 1, MaxPlayers);
		return 1.0f + 0.20f * (static_cast<float>(N - 1) / static_cast<float>(MaxPlayers - 1));
	}

	inline int32 ScaleAttackDamage(int32 BaseDamage, int32 PlayerCount)
	{
		if (BaseDamage <= 0)
		{
			return 0;
		}
		const int32 Scaled = FMath::RoundToInt(static_cast<float>(BaseDamage) * DamageScale(PlayerCount));
		return FMath::Clamp(Scaled, 1, MaxNonLethalSingleHit);
	}

	// ---- Foundry yard spatial rules ----

	inline bool IsInFoundryYard(const FVector& Point, const FVector& ArenaCenter = DefaultArenaCenter())
	{
		const double DeltaZ = FMath::Abs(Point.Z - ArenaCenter.Z);
		if (DeltaZ > static_cast<double>(YardMaxDeltaZCm))
		{
			return false;
		}
		return FVector::DistSquared2D(Point, ArenaCenter) <= FMath::Square(static_cast<double>(ArenaRadiusCm));
	}

	/** Safe arrival alcove near (-2240, 0) from arena center: no auto-aggro or unsoaked splash inside. */
	inline bool IsInArrivalAlcove(const FVector& Point, const FVector& ArenaCenter = DefaultArenaCenter())
	{
		if (!IsInFoundryYard(Point, ArenaCenter))
		{
			return false;
		}
		const FVector Local = Point - ArenaCenter;
		const FVector2D Arrival2D(ArrivalOffsetX, 0.0);
		const FVector2D Local2D(Local.X, Local.Y);
		if (FVector2D::DistSquared(Local2D, Arrival2D) <= FMath::Square(static_cast<double>(ArrivalAlcoveRadiusCm)))
		{
			return true;
		}
		return Local.X <= static_cast<double>(ArrivalAlcoveMaxLocalX) && FMath::Abs(Local.Y) <= 750.0;
	}

	inline FVector ClampToPursuitRadius(const FVector& Point, const FVector& ArenaCenter = DefaultArenaCenter())
	{
		FVector Offset = Point - ArenaCenter;
		Offset.Z = 0.0;
		const double DistSq = Offset.SizeSquared2D();
		const double MaxR = static_cast<double>(PursuitRadiusCm);
		if (DistSq > MaxR * MaxR)
		{
			const double Dist = FMath::Sqrt(DistSq);
			Offset *= (MaxR / Dist);
		}
		return FVector(ArenaCenter.X + Offset.X, ArenaCenter.Y + Offset.Y, ArenaCenter.Z);
	}

	/**
	 * Computes exact rush travel distance along Dir2D before reaching PursuitRadiusCm (2350 cm),
	 * capped at RushMaxLengthCm (1440 cm = 900 cm/s * 1.6s).
	 */
	inline float ComputeRushLengthCm(const FVector& Origin, const FVector& Dir2D, const FVector& ArenaCenter = DefaultArenaCenter())
	{
		FVector Dir = Dir2D;
		Dir.Z = 0.0;
		if (!Dir.Normalize())
		{
			return 0.f;
		}
		const double Px = Origin.X - ArenaCenter.X;
		const double Py = Origin.Y - ArenaCenter.Y;
		const double R = static_cast<double>(PursuitRadiusCm);
		const double B = Px * Dir.X + Py * Dir.Y;
		const double C = Px * Px + Py * Py - R * R;
		const double Disc = B * B - C;
		if (Disc <= 0.0)
		{
			return 0.f;
		}
		const double MaxDist = -B + FMath::Sqrt(Disc);
		if (MaxDist <= 0.0)
		{
			return 0.f;
		}
		return static_cast<float>(FMath::Min(MaxDist, static_cast<double>(RushMaxLengthCm)));
	}

	inline float ComputeRushDurationSec(float RushLengthCm)
	{
		if (RushLengthCm <= KINDA_SMALL_NUMBER)
		{
			return 0.f;
		}
		return FMath::Clamp(RushLengthCm / RushSpeedCmPerSec, RushMinDurationSec, RushMaxDurationSec);
	}

	// ---- Vapor sweep & safe-side geometry (matches BullPose.h SweepArc/SweepYaw) ----

	struct FSweepArc
	{
		float FromDeg = 0.f;
		float ToDeg = 0.f;
		bool bAny = false;
	};

	inline FSweepArc ComputeSweepArc(uint8 BrokenMask)
	{
		const bool bLeftIntact = (BrokenMask & LeftValveBit) == 0;
		const bool bRightIntact = (BrokenMask & RightValveBit) == 0;
		return FSweepArc{
			bLeftIntact ? -SweepMaxAngleDeg : 0.f,
			bRightIntact ? SweepMaxAngleDeg : 0.f,
			bLeftIntact || bRightIntact
		};
	}

	inline float ComputeSweepYawDeg(float VentProgress01, uint8 BrokenMask)
	{
		const FSweepArc Arc = ComputeSweepArc(BrokenMask);
		if (!Arc.bAny)
		{
			return 0.f;
		}
		const float K = FMath::Clamp((VentProgress01 - 0.06f) / 0.88f, 0.f, 1.f);
		const float Smooth = K * K * (3.f - 2.f * K);
		const float Blend = K * 0.6f + Smooth * 0.4f;
		return FMath::Lerp(Arc.FromDeg, Arc.ToDeg, Blend);
	}

	inline bool IsVentJetActive(float VentProgress01, uint8 BrokenMask)
	{
		return VentProgress01 > VentActiveStart01
			&& VentProgress01 < VentActiveEnd01
			&& (BrokenMask & BothValvesMask) != BothValvesMask;
	}

	/**
	 * Computes the swept angular damage interval [OutMinDeg, OutMaxDeg] between PrevVent01 and CurrVent01,
	 * strictly clamped to the intact valve arc so a broken safe side NEVER takes spillover damage.
	 */
	inline bool ComputeClampedSweepWindowDeg(
		float PrevVent01,
		float CurrVent01,
		uint8 BrokenMask,
		float& OutMinDeg,
		float& OutMaxDeg)
	{
		const FSweepArc Arc = ComputeSweepArc(BrokenMask);
		if (!Arc.bAny || !IsVentJetActive(CurrVent01, BrokenMask))
		{
			OutMinDeg = 0.f;
			OutMaxDeg = 0.f;
			return false;
		}

		const float ClampedPrev = FMath::Clamp(PrevVent01, VentActiveStart01, VentActiveEnd01);
		const float YawA = ComputeSweepYawDeg(ClampedPrev, BrokenMask);
		const float YawB = ComputeSweepYawDeg(CurrVent01, BrokenMask);
		const float RawMin = FMath::Min(YawA, YawB) - SweepHalfWidthDeg;
		const float RawMax = FMath::Max(YawA, YawB) + SweepHalfWidthDeg;

		OutMinDeg = FMath::Max(Arc.FromDeg, RawMin);
		OutMaxDeg = FMath::Min(Arc.ToDeg, RawMax);
		return OutMaxDeg >= OutMinDeg;
	}

	inline bool IsPointInClampedSweep(
		const FVector& Point,
		const FVector& CastOrigin,
		const FVector& CastDir2D,
		float PrevVent01,
		float CurrVent01,
		uint8 BrokenMask)
	{
		float MinDeg = 0.f;
		float MaxDeg = 0.f;
		if (!ComputeClampedSweepWindowDeg(PrevVent01, CurrVent01, BrokenMask, MinDeg, MaxDeg))
		{
			return false;
		}
		if (FMath::Abs(Point.Z - CastOrigin.Z) > static_cast<double>(MaxAttackDeltaZCm))
		{
			return false;
		}

		FVector Fwd = CastDir2D;
		Fwd.Z = 0.0;
		if (!Fwd.Normalize())
		{
			return false;
		}
		const FVector Right(-Fwd.Y, Fwd.X, 0.0); // UE +Y right of +X forward

		FVector Delta = Point - CastOrigin;
		Delta.Z = 0.0;
		const double DistSq = Delta.SizeSquared2D();
		if (DistSq < 1.0 || DistSq > FMath::Square(static_cast<double>(SweepLengthCm)))
		{
			return false;
		}

		const double FwdDot = FVector::DotProduct(Fwd, Delta);
		const double RightDot = FVector::DotProduct(Right, Delta);
		const float RelYawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(RightDot, FwdDot)));

		// Strict safe-side guard when one valve is broken: never clip past 0 deg into the broken side.
		const bool bLeftBroken = (BrokenMask & LeftValveBit) != 0;
		const bool bRightBroken = (BrokenMask & RightValveBit) != 0;
		if (bLeftBroken && !bRightBroken && RelYawDeg < 0.f)
		{
			return false;
		}
		if (bRightBroken && !bLeftBroken && RelYawDeg > 0.f)
		{
			return false;
		}

		return RelYawDeg >= MinDeg && RelYawDeg <= MaxDeg;
	}

	/** Swept corridor test along the locked rush line (half-width 180 cm). */
	inline bool IsPointInRushSweep(
		const FVector& Point,
		const FVector& CastOrigin,
		const FVector& CastDir2D,
		float PrevTravelCm,
		float CurrTravelCm,
		float HalfWidthCm = RushHalfWidthCm)
	{
		if (FMath::Abs(Point.Z - CastOrigin.Z) > static_cast<double>(MaxAttackDeltaZCm))
		{
			return false;
		}
		FVector Fwd = CastDir2D;
		Fwd.Z = 0.0;
		if (!Fwd.Normalize())
		{
			return false;
		}
		const FVector Right(-Fwd.Y, Fwd.X, 0.0);
		FVector Delta = Point - CastOrigin;
		Delta.Z = 0.0;

		const double Lateral = FMath::Abs(FVector::DotProduct(Right, Delta));
		if (Lateral > static_cast<double>(HalfWidthCm))
		{
			return false;
		}

		const double Along = FVector::DotProduct(Fwd, Delta);
		const double MinAlong = static_cast<double>(FMath::Min(PrevTravelCm, CurrTravelCm) - RushBodyBackPadCm);
		const double MaxAlong = static_cast<double>(FMath::Max(PrevTravelCm, CurrTravelCm) + RushBodyFrontPadCm);
		return Along >= MinAlong && Along <= MaxAlong;
	}

	inline bool IsPointInCircle(
		const FVector& Point,
		const FVector& Center,
		float RadiusCm,
		float MaxDeltaZ = MaxAttackDeltaZCm)
	{
		if (RadiusCm <= 0.f)
		{
			return false;
		}
		if (FMath::Abs(Point.Z - Center.Z) > static_cast<double>(MaxDeltaZ))
		{
			return false;
		}
		return FVector::DistSquared2D(Point, Center) <= FMath::Square(static_cast<double>(RadiusCm));
	}

	// ---- Gold shared pressure ring mitigation ----

	inline int32 ComputeRequiredSoakers(int32 ActiveYardPlayers)
	{
		const int32 N = FMath::Clamp(ActiveYardPlayers, 1, MaxPlayers);
		if (N <= 1) return 1;
		if (N <= 4) return 2;
		if (N <= 6) return 3;
		return 4;
	}

	struct FPressureOutcome
	{
		bool bContained = false;
		bool bUnsoakedYardBurst = false;
		int32 SoakerDamage = 0;
		int32 UnsoakedDamage = 0;
	};

	inline FPressureOutcome EvaluatePressureCollapse(int32 SoakerCount, int32 RequiredSoakers, int32 ScaledPlayers)
	{
		FPressureOutcome Out;
		const int32 SafeReq = FMath::Max(1, RequiredSoakers);
		const int32 SafeSoakers = FMath::Max(0, SoakerCount);

		if (SafeSoakers <= 0)
		{
			Out.bUnsoakedYardBurst = true;
			Out.UnsoakedDamage = ScaleAttackDamage(BasePressureUnsoaked, ScaledPlayers);
			return Out;
		}

		if (SafeSoakers >= SafeReq)
		{
			Out.bContained = true;
			const int32 Raw = (SafeReq == 1 && SafeSoakers == 1)
				? BasePressureSoloContained
				: FMath::Clamp(FMath::RoundToInt(static_cast<float>(BasePressureGroupPool) / static_cast<float>(SafeSoakers)), 14, 28);
			Out.SoakerDamage = ScaleAttackDamage(Raw, ScaledPlayers);
			return Out;
		}

		// Partial soak: soakers absorb the blast so teammates outside take 0, at heavier non-lethal cost.
		const float Ratio = FMath::Clamp(static_cast<float>(SafeSoakers) / static_cast<float>(SafeReq), 0.f, 1.f);
		const int32 Raw = FMath::RoundToInt(FMath::Lerp(
			static_cast<float>(BasePressurePartialMax),
			static_cast<float>(BasePressurePartialMin),
			Ratio));
		Out.SoakerDamage = ScaleAttackDamage(Raw, ScaledPlayers);
		return Out;
	}

	// ---- Guest-ID-keyed threat & contribution ledger (reconnect-safe through 12s hold) ----

	struct FThreatRecord
	{
		float Threat = 0.f;
		double LastActiveTime = -1000.0;
	};

	struct FTargetCandidate
	{
		FString GuestId;
		FVector Location = FVector::ZeroVector;
	};

	struct FBullThreatLedger
	{
		TMap<FString, FThreatRecord> ThreatByGuest;
		TMap<FString, int32> ContributionByGuest;
		TMap<FString, double> LastDamageTimeByGuest;
		TMap<FString, int32> HealingDoneByGuest;

		void Reset()
		{
			ThreatByGuest.Reset();
			ContributionByGuest.Reset();
			LastDamageTimeByGuest.Reset();
			HealingDoneByGuest.Reset();
		}

		void RecordHit(const FString& GuestId, int32 AppliedDamage, float ThreatGain, double Now)
		{
			if (GuestId.IsEmpty())
			{
				return;
			}
			if (AppliedDamage > 0)
			{
				ContributionByGuest.FindOrAdd(GuestId) += AppliedDamage;
				LastDamageTimeByGuest.FindOrAdd(GuestId) = Now;
			}
			FThreatRecord& Rec = ThreatByGuest.FindOrAdd(GuestId);
			Rec.Threat += FMath::Max(0.f, ThreatGain);
			Rec.LastActiveTime = Now;
		}

		/** Reliable Vanguard Taunt: snaps taunter above highest active threat plus lead margin. */
		void RecordTaunt(
			const FString& GuestId,
			int32 AppliedDamage,
			float BaseThreatGain,
			double Now,
			float LeadScale = 1.10f,
			float LeadFlat = 45.f)
		{
			if (GuestId.IsEmpty())
			{
				return;
			}
			const float MaxExisting = GetMaxThreat();
			const float Current = GetThreat(GuestId);
			const float Desired = FMath::Max(Current + FMath::Max(0.f, BaseThreatGain), MaxExisting * LeadScale + LeadFlat);
			RecordHit(GuestId, AppliedDamage, FMath::Max(0.f, Desired - Current), Now);
		}

		/** Rewards Kinetic Guard blocks with sustained threat without manufacturing fake damage. */
		void RecordGuardBlock(const FString& GuestId, float ThreatGain, double Now)
		{
			if (GuestId.IsEmpty() || ThreatGain <= 0.f)
			{
				return;
			}
			FThreatRecord& Rec = ThreatByGuest.FindOrAdd(GuestId);
			Rec.Threat += ThreatGain;
			Rec.LastActiveTime = Now;
		}

		bool HasRecentDamageContribution(const FString& GuestId, double Now, double WindowSec = 15.0) const
		{
			if (GuestId.IsEmpty() || GetContribution(GuestId) <= 0)
			{
				return false;
			}
			const double* LastHit = LastDamageTimeByGuest.Find(GuestId);
			return LastHit != nullptr && (Now - *LastHit) <= WindowSec;
		}

		/**
		 * Records effective healing threat and support loot eligibility without creating fake damage.
		 * Requires the patient to have dealt real damage recently in this active encounter.
		 */
		bool RecordHealing(
			const FString& HealerId,
			const FString& PatientId,
			int32 EffectiveRestoredHp,
			float ThreatGain,
			double Now,
			bool& bOutNewlyEarnedCredit,
			double RecentWindowSec = 15.0,
			int32 MinCreditHp = 20)
		{
			bOutNewlyEarnedCredit = false;
			if (HealerId.IsEmpty() || PatientId.IsEmpty() || HealerId == PatientId || EffectiveRestoredHp <= 0)
			{
				return false;
			}
			if (!HasRecentDamageContribution(PatientId, Now, RecentWindowSec))
			{
				return false;
			}

			FThreatRecord& Rec = ThreatByGuest.FindOrAdd(HealerId);
			Rec.Threat += FMath::Max(0.f, ThreatGain);
			Rec.LastActiveTime = Now;

			int32& TotalHealed = HealingDoneByGuest.FindOrAdd(HealerId);
			TotalHealed += EffectiveRestoredHp;
			if (TotalHealed >= MinCreditHp && !ContributionByGuest.Contains(HealerId))
			{
				ContributionByGuest.Add(HealerId, 0);
				bOutNewlyEarnedCredit = true;
			}
			return true;
		}

		// A successful rescue counts as support. Keep the damage ledger exact and don't manufacture threat.
		bool RecordRescue(const FString& Helper, const FString& Ally)
		{
			if (Helper.IsEmpty() || Helper == Ally || GetContribution(Ally) <= 0) return false;
			ContributionByGuest.FindOrAdd(Helper, 0);
			return true;
		}

		void MarkActive(const FString& GuestId, double Now)
		{
			if (GuestId.IsEmpty())
			{
				return;
			}
			if (FThreatRecord* Rec = ThreatByGuest.Find(GuestId))
			{
				Rec->LastActiveTime = Now;
			}
		}

		bool HasThreat(const FString& GuestId) const
		{
			const FThreatRecord* Rec = ThreatByGuest.Find(GuestId);
			return Rec && Rec->Threat > 0.f;
		}

		float GetThreat(const FString& GuestId) const
		{
			const FThreatRecord* Rec = ThreatByGuest.Find(GuestId);
			return Rec ? Rec->Threat : 0.f;
		}

		float GetMaxThreat() const
		{
			float MaxVal = 0.f;
			for (const TPair<FString, FThreatRecord>& Pair : ThreatByGuest)
			{
				MaxVal = FMath::Max(MaxVal, Pair.Value.Threat);
			}
			return MaxVal;
		}

		float GetThreatRatio(const FString& GuestId) const
		{
			if (GuestId.IsEmpty())
			{
				return 0.f;
			}
			const float MaxVal = GetMaxThreat();
			if (MaxVal <= KINDA_SMALL_NUMBER)
			{
				return 0.f;
			}
			return FMath::Clamp(GetThreat(GuestId) / MaxVal, 0.f, 1.f);
		}

		int32 GetContribution(const FString& GuestId) const
		{
			const int32* Val = ContributionByGuest.Find(GuestId);
			return Val ? *Val : 0;
		}

		int32 GetHealingDone(const FString& GuestId) const
		{
			const int32* Val = HealingDoneByGuest.Find(GuestId);
			return Val ? *Val : 0;
		}

		int32 ParticipantCount() const { return ContributionByGuest.Num(); }
		int32 ActiveThreatCount() const { return ThreatByGuest.Num(); }

		/**
		 * Prunes threat entries only after HoldGraceSec (13s > 12s seat hold) without activity.
		 * Contribution ledger stays intact until full encounter reset.
		 */
		void PruneExpiredThreat(double Now, double HoldGraceSec = static_cast<double>(ThreatHoldGraceSec))
		{
			for (auto It = ThreatByGuest.CreateIterator(); It; ++It)
			{
				if (Now - It.Value().LastActiveTime > HoldGraceSec)
				{
					It.RemoveCurrent();
				}
			}
		}

		/** Selects the highest-priority valid yard candidate, honoring active Taunt and sustained focus stickiness. */
		int32 SelectTargetIndex(
			TConstArrayView<FTargetCandidate> Candidates,
			const FVector& BullLoc,
			const FString& TauntedGuestId,
			double TauntedUntil,
			const FString& StickyGuestId,
			double Now) const
		{
			if (Candidates.IsEmpty())
			{
				return INDEX_NONE;
			}

			if (Now < TauntedUntil && !TauntedGuestId.IsEmpty())
			{
				for (int32 Idx = 0; Idx < Candidates.Num(); ++Idx)
				{
					if (Candidates[Idx].GuestId == TauntedGuestId)
					{
						return Idx;
					}
				}
			}

			int32 BestIdx = INDEX_NONE;
			float BestScore = -FLT_MAX;
			for (int32 Idx = 0; Idx < Candidates.Num(); ++Idx)
			{
				const FTargetCandidate& C = Candidates[Idx];
				const float Threat = GetThreat(C.GuestId);
				const float Sticky = (!StickyGuestId.IsEmpty() && C.GuestId == StickyGuestId)
					? (24.f + Threat * StickyHysteresisRatio)
					: 0.f;
				const float Dist = static_cast<float>(FVector::Dist2D(BullLoc, C.Location));
				const float Score = Threat + Sticky - Dist * 0.04f;
				if (Score > BestScore)
				{
					BestScore = Score;
					BestIdx = Idx;
				}
			}
			return BestIdx;
		}
	};

	// ---- Deterministic boss attack selection ----

	enum class EAttackChoice : uint8
	{
		None = 0,
		Sweep = 1,
		Rush = 2,
		Smash = 3,
		Pressure = 4,
	};

	struct FAttackSelectInput
	{
		uint8 BrokenMask = 0;
		float TargetDistCm = 0.f;
		float RushAvailableLengthCm = 0.f;
		bool bFacingTarget = false;
		bool bHasPressureTarget = false;
		double Now = 0.0;
		double SweepReadyAt = 0.0;
		double RushReadyAt = 0.0;
		double SmashReadyAt = 0.0;
		double PressureReadyAt = 0.0;
		EAttackChoice LastChoice = EAttackChoice::None;
	};

	inline EAttackChoice SelectNextAttack(const FAttackSelectInput& In)
	{
		const bool bBothBroken = (In.BrokenMask & BothValvesMask) == BothValvesMask;
		const bool bCanSweep = !bBothBroken && In.bFacingTarget && In.Now >= In.SweepReadyAt
			&& In.TargetDistCm <= SweepLengthCm * 0.94f;
		const bool bCanRush = In.bFacingTarget && In.Now >= In.RushReadyAt
			&& In.RushAvailableLengthCm >= RushMinLengthCm
			&& In.TargetDistCm >= (bBothBroken ? 220.f : 380.f)
			&& In.TargetDistCm <= RushMaxLengthCm;
		const bool bCanSmash = In.bFacingTarget && In.Now >= In.SmashReadyAt
			&& In.TargetDistCm <= SmashRadiusCm * 0.95f;
		const bool bCanPressure = In.bHasPressureTarget && In.Now >= In.PressureReadyAt
			&& In.LastChoice != EAttackChoice::Pressure;

		// Gold Pressure Ring takes priority when ready and not repeated back-to-back.
		if (bCanPressure && In.TargetDistCm <= 2200.f)
		{
			return EAttackChoice::Pressure;
		}

		// Both valves broken: shut off chamber sweep and emphasize Ram.
		if (bBothBroken)
		{
			if (bCanRush && (In.LastChoice != EAttackChoice::Rush || !bCanSmash))
			{
				return EAttackChoice::Rush;
			}
			if (bCanSmash)
			{
				return EAttackChoice::Smash;
			}
			if (bCanRush)
			{
				return EAttackChoice::Rush;
			}
			return EAttackChoice::None;
		}

		// At least one valve intact: mix Sweep, Smash, and Ram smoothly by distance and variety.
		if (bCanSweep && In.TargetDistCm >= 260.f && In.LastChoice != EAttackChoice::Sweep)
		{
			return EAttackChoice::Sweep;
		}
		if (bCanSmash && (In.TargetDistCm <= 380.f || In.LastChoice == EAttackChoice::Sweep))
		{
			return EAttackChoice::Smash;
		}
		if (bCanRush && In.TargetDistCm >= 420.f && In.LastChoice != EAttackChoice::Rush)
		{
			return EAttackChoice::Rush;
		}
		if (bCanSweep)
		{
			return EAttackChoice::Sweep;
		}
		if (bCanSmash)
		{
			return EAttackChoice::Smash;
		}
		if (bCanRush)
		{
			return EAttackChoice::Rush;
		}
		return EAttackChoice::None;
	}
}
